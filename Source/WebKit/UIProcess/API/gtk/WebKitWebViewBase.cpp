/*
 * Copyright (C) 2010 Apple Inc. All rights reserved.
 * Portions Copyright (c) 2010 Motorola Mobility, Inc. All rights reserved.
 * Copyright (C) 2013 Gustavo Noronha Silva <gns@gnome.org>.
 * Copyright (C) 2011, 2020 Igalia S.L.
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
#include "WebKitWebViewBase.h"

#include "APIPageConfiguration.h"
#include "AcceleratedBackingStore.h"
#include "Display.h"
#include "DragSource.h"
#include "DrawingAreaProxyCoordinatedGraphics.h"
#include "DropTarget.h"
#include "EditorState.h"
#include "GRefPtrGtk.h"
#include "GUniquePtrGtk.h"
#include "GtkUtilities.h"
#include "GtkVersioning.h"
#include "InPageDragSession.h"
#include "InputMethodFilter.h"
#include "KeyAutoRepeatHandler.h"
#include "KeyBindingTranslator.h"
#include "NativeWebKeyboardEvent.h"
#include "NativeWebMouseEvent.h"
#include "NativeWebTouchEvent.h"
#include "NativeWebWheelEvent.h"
#include "PageClientImpl.h"
#include "PointerLockManager.h"
#include "ScreenManager.h"
#include "ToplevelWindow.h"
#include "TouchActionPanFilter.h"
#include "TouchGestureDetector.h"
#include "ViewGestureController.h"
#include "WebEventFactory.h"
#include "WebInspectorUIProxy.h"
#include "WebKit2Initialize.h"
#include "WebKitEmojiChooser.h"
#include "WebKitInitialize.h"
#include "WebKitInputMethodContextImplGtk.h"
#include "WebKitPrivate.h"
#include "WebKitWebViewAccessible.h"
#include "WebKitWebViewBaseInternal.h"
#include "WebKitWebViewBasePrivate.h"
#include "WebPageGroup.h"
#include "WebPageProxy.h"
#include "WebPopupMenuProxyGtk.h"
#include "WebPreferences.h"
#include "WebProcessPool.h"
#include "WebUserContentControllerProxy.h"
#include <WebCore/ActivityState.h>
#include <WebCore/Image.h>
#include <WebCore/NativeImage.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/PlatformMouseEvent.h>
#include <WebCore/PointerEvent.h>
#include <WebCore/RefPtrCairo.h>
#include <WebCore/Region.h>
#include <WebCore/Scrollbar.h>
#include <WebCore/SkiaUtilities.h>
#include <WebCore/SystemSettings.h>
#include <WebCore/TouchAction.h>
#include <cmath>
#include <gdk/gdk.h>
#include <gdk/gdkkeysyms.h>
#include <glib-object.h>
#include <glib/gi18n-lib.h>
#include <memory>
#include <pal/system/SleepDisabler.h>
#include <utility>
#include <wtf/Compiler.h>
#include <wtf/HashMap.h>
#include <wtf/MathExtras.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/NotFound.h>
#include <wtf/glib/GLibExtras.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/RunLoopSourcePriority.h>
#include <wtf/glib/WTFGType.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

#if ENABLE(FULLSCREEN_API)
#include "WebFullScreenManagerProxy.h"
#endif

#if USE(GTK4) && defined(GTK_ACCESSIBILITY_ATSPI)
#include <gtk/a11y/gtkatspi.h>
#endif

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
IGNORE_CLANG_WARNINGS_BEGIN("cast-align")
#include <skia/core/SkColorSpace.h>
#include <skia/core/SkPixmap.h>
IGNORE_CLANG_WARNINGS_END
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

using namespace WebKit;
using namespace WebCore;

struct _WebKitWebViewBasePrivate;

namespace WTF {
template<typename T> struct IsDeprecatedTimerSmartPointerException;
template<> struct IsDeprecatedTimerSmartPointerException<_WebKitWebViewBasePrivate> : std::true_type { };
}

#if !USE(GTK4)
struct ClickCounter {
public:
    void reset()
    {
        currentClickCount = 0;
        previousClickPoint = IntPoint();
        previousClickTime = 0;
        previousClickButton = 0;
    }

    int currentClickCountForGdkButtonEvent(GdkEvent* event)
    {
        int doubleClickDistance = 250;
        int doubleClickTime = 5;
        g_object_get(gtk_settings_get_for_screen(gdk_event_get_screen(event)),
            "gtk-double-click-distance", &doubleClickDistance, "gtk-double-click-time", &doubleClickTime, nullptr);

        // GTK+ only counts up to triple clicks, but WebCore wants to know about
        // quadruple clicks, quintuple clicks, ad infinitum. Here, we replicate the
        // GDK logic for counting clicks.
        guint32 eventTime = gdk_event_get_time(event);
        if (!eventTime) {
            // Real events always have a non-zero time, but events synthesized
            // by the WTR do not and we must calculate a time manually. This time
            // is not calculated in the WTR, because GTK+ does not work well with
            // anything other than GDK_CURRENT_TIME on synthesized events.
            eventTime = g_get_monotonic_time() / 1000;
        }

        GdkEventType type;
        guint button;
        double x, y;
        gdk_event_get_coords(event, &x, &y);
        gdk_event_get_button(event, &button);
        type = gdk_event_get_event_type(event);

        if ((type == GDK_2BUTTON_PRESS || type == GDK_3BUTTON_PRESS)
            || ((std::abs(x - previousClickPoint.x()) < doubleClickDistance)
                && (std::abs(y - previousClickPoint.y()) < doubleClickDistance)
                && (eventTime - previousClickTime < static_cast<unsigned>(doubleClickTime))
                && (button == previousClickButton)))
            currentClickCount++;
        else
            currentClickCount = 1;

        previousClickPoint = IntPoint(x, y);
        previousClickButton = button;
        previousClickTime = eventTime;

        return currentClickCount;
    }

private:
    int currentClickCount;
    IntPoint previousClickPoint;
    unsigned previousClickButton;
    int previousClickTime;
};
#endif

struct MotionEvent {
    MotionEvent(const FloatPoint& position, const FloatPoint& globalPosition, WebMouseEventButton button, unsigned short buttons, OptionSet<WebEventModifier> modifiers)
        : position(position)
        , globalPosition(globalPosition)
        , button(button)
        , buttons(buttons)
        , modifiers(modifiers)
    {
    }

    MotionEvent(GtkWidget* widget, GdkEvent* event)
    {
        double x, y, xRoot, yRoot;
        GdkModifierType state;
        if (event) {
            gdk_event_get_coords(event, &x, &y);
            gdk_event_get_root_coords(event, &xRoot, &yRoot);
            gdk_event_get_state(event, &state);
        } else {
            auto* device = gdk_seat_get_pointer(gdk_display_get_default_seat(gtk_widget_get_display(widget)));
            widgetDevicePosition(widget, device, &x, &y, &state);
            auto rootPoint = widgetRootCoords(widget, x, y);
            xRoot = rootPoint.x();
            yRoot = rootPoint.y();
        }

        position = FloatPoint(x, y);
        globalPosition = FloatPoint(xRoot, yRoot);
        setState(state);
    }

    MotionEvent(FloatPoint&& position, FloatPoint&& globalPosition, GdkModifierType state)
        : position(WTF::move(position))
        , globalPosition(WTF::move(globalPosition))
    {
        setState(state);
    }

    void setState(GdkModifierType state)
    {
        if (state & GDK_CONTROL_MASK)
            modifiers.add(WebEventModifier::ControlKey);
        if (state & GDK_SHIFT_MASK)
            modifiers.add(WebEventModifier::ShiftKey);
        if (state & GDK_MOD1_MASK)
            modifiers.add(WebEventModifier::AltKey);
        if (state & GDK_META_MASK)
            modifiers.add(WebEventModifier::MetaKey);

        if (state & GDK_BUTTON1_MASK) {
            button = WebMouseEventButton::Left;
            buttons |= 1;
        }
        if (state & GDK_BUTTON2_MASK) {
            button = WebMouseEventButton::Middle;
            buttons |= 4;
        }
        if (state & GDK_BUTTON3_MASK) {
            button = WebMouseEventButton::Right;
            buttons |= 2;
        }
        if (state & GDK_BUTTON4_MASK) {
            button = WebMouseEventButton::Back;
            buttons |= 8;
        }
        if (state & GDK_BUTTON5_MASK) {
            button = WebMouseEventButton::Forward;
            buttons |= 16;
        }
    }

    FloatSize delta(GdkEvent* event)
    {
        double x, y;
        gdk_event_get_root_coords(event, &x, &y);
        return FloatPoint(x, y) - globalPosition;
    }

    FloatPoint position;
    FloatPoint globalPosition;
    WebMouseEventButton button { WebMouseEventButton::None };
    unsigned short buttons { 0 };
    OptionSet<WebEventModifier> modifiers;
};

#if !USE(GTK4)
typedef HashMap<GtkWidget*, IntRect> WebKitWebViewChildrenMap;
typedef HashMap<uint32_t, GUniquePtr<GdkEvent>> TouchEventsMap;
#else
typedef HashMap<uint32_t, GRefPtr<GdkEvent>> TouchEventsMap;
#endif

struct _WebKitWebViewBasePrivate {
    _WebKitWebViewBasePrivate()
        : pageScaleFactor(1.0)
#if GTK_CHECK_VERSION(3, 24, 0)
        , releaseEmojiChooserTimer(RunLoop::mainSingleton(), "_WebKitWebViewBasePrivate::ReleaseEmojiChooserTimer"_s, this, &_WebKitWebViewBasePrivate::releaseEmojiChooserTimerFired)
#endif
    {
#if GTK_CHECK_VERSION(3, 24, 0)
        releaseEmojiChooserTimer.setPriority(RunLoopSourcePriority::ReleaseUnusedResourcesTimer);
#endif
    }

#if GTK_CHECK_VERSION(3, 24, 0)
    void releaseEmojiChooserTimerFired()
    {
#if USE(GTK4)
        g_clear_pointer(&emojiChooser, gtk_widget_unparent);
#else
        if (emojiChooser) {
            gtk_widget_destroy(emojiChooser);
            emojiChooser = nullptr;
        }
#endif
    }
#endif

#if !USE(GTK4)
    WebKitWebViewChildrenMap children;
#endif
    const std::unique_ptr<PageClientImpl> pageClient;
    RefPtr<WebPageProxy> pageProxy;
    IntSize viewSize { };
#if USE(GTK4)
    Vector<GRefPtr<GdkEvent>> keyEventsToPropagate;
    Vector<GRefPtr<GdkEvent>> wheelEventsToPropagate;
#else
    bool shouldForwardNextKeyEvent { false };
    bool shouldForwardNextWheelEvent { false };
#endif
#if !USE(GTK4)
    ClickCounter clickCounter;
#endif
    UTF8CString tooltipText;
    IntRect tooltipArea;
    WebHitTestResultData::IsScrollbar mouseIsOverScrollbar;
#if USE(GTK4)
#ifdef GTK_ACCESSIBILITY_ATSPI
    GRefPtr<GtkAccessible> socketAccessible;
#endif
#else
    GRefPtr<AtkObject> accessible;
#endif
    GtkWidget* dialog { nullptr };
    GtkWidget* inspectorView { nullptr };
    AttachmentSide inspectorAttachmentSide { AttachmentSide::Bottom };
    unsigned inspectorViewSize { 0 };
#if ENABLE(CONTEXT_MENUS)
#if USE(GTK4)
    GRefPtr<GdkEvent> contextMenuEvent;
#else
    GUniquePtr<GdkEvent> contextMenuEvent;
#endif
    WebContextMenuProxyGtk* activeContextMenuProxy { nullptr };
#endif // ENABLE(CONTEXT_MENUS)
    InputMethodFilter inputMethodFilter;
    KeyAutoRepeatHandler keyAutoRepeatHandler;
    KeyBindingTranslator keyBindingTranslator;
    TouchEventsMap touchEvents;
    IntSize contentsSize;
    std::optional<MotionEvent> lastMotionEvent;
    bool isBlank;
    bool shouldNotifyFocusEvents { true };

    ToplevelWindow* toplevelOnScreenWindow { nullptr };

    OptionSet<ActivityState> activityState;
    PlatformDisplayID displayID;
    double pageScaleFactor; // Adjusts all CSS units to match fontDPI

#if ENABLE(FULLSCREEN_API)
    WebFullScreenManagerProxy::FullscreenState fullScreenState;
    bool windowWasAlreadyInFullScreen;
    std::unique_ptr<PAL::SleepDisabler> sleepDisabler;
#endif

    RefPtr<AcceleratedBackingStore> acceleratedBackingStore;

#if ENABLE(DRAG_SUPPORT)
    std::unique_ptr<DragSource> dragSource;
    std::unique_ptr<DropTarget> dropTarget;
    InPageDragSession synthesizedDragSession;
#endif

    GtkGesture* touchpadZoomGesture;
    // Whether touchpadZoomGesture began with touchscreen events, which it ignores.
    bool touchpadZoomGestureIgnored { false };
    RefPtr<ViewGestureController> viewGestureController;
    bool isBackForwardNavigationGestureEnabled { false };

#if GTK_CHECK_VERSION(3, 24, 0)
    GtkWidget* emojiChooser;
    CompletionHandler<void(String&&)> emojiChooserCompletionHandler;
    RunLoop::Timer releaseEmojiChooserTimer;
#endif

#if ENABLE(TOUCH_EVENTS)
    TouchGestureDetector touchGestureDetector;
    // The GtkSettings for the gestures, read when a touch sequence starts.
    struct TouchSettings {
        double dragThreshold { 0 };
        Seconds longPressTime;
        Seconds doubleClickTime;
    };
    TouchSettings touchSettings;
    // When the finger of a tap touched down. As GtkGestureLongPress, a finger held still for longPressTime is a
    // long press. This is decided from the times of the touch events, not from when the page answers them.
    MonotonicTime touchDownTime;
    unsigned touchModifiers { 0 };
    struct LastTap {
        MonotonicTime touchDownTime;
        int clickCount { 0 };
    };
    std::optional<LastTap> lastTap;
    struct TouchDrag {
        FloatPoint startPosition;
        FloatPoint position;
        bool emulatesMouse { false };
        // Whether the drag scrolls: touch-action can keep it from scrolling. The page can't cancel a scroll once
        // it has begun, but it can still cancel the touch events of a drag that doesn't scroll.
        bool isPanning { false };
    };
    std::optional<TouchDrag> touchDrag;
    TouchActionPanFilter touchActionPanFilter;
    bool isTouchZooming { false };
    // Like a pan once its drag has begun, a zoom can't be cancelled by the page once it has changed the scale.
    bool touchZoomChanged { false };
    // Claims a touch sequence once it moves farther than the drag threshold, without waiting for the page, so that
    // ancestors such as AdwNavigationView don't also swipe. When an ancestor claims it first, the touches are
    // cancelled for the page.
    GtkGesture* touchClaimGesture;
    // The first finger of the touch sequence of the page, which touchClaimGesture follows. GTK denies the gesture
    // the other fingers right away, since it follows a single one, so their states don't tell anything.
    GdkEventSequence* touchClaimSequence { nullptr };
    // The GDK sequences that a gesture of an ancestor in the bubble phase took from the page, and those that touched
    // down while it had them: they aren't sent to the page until all of them have ended, so that another finger
    // doesn't start a new touch sequence, a tap for example, during the gesture of the ancestor. Their events still
    // reach the web view, its event controllers run before those of the ancestor, so their ends are seen.
    HashSet<uint32_t> touchSequencesOwnedByAncestor;
    // Set from when a touch sequence is cancelled for the page until the page answers the touch cancel: the gestures
    // of the touch events that were sent before it are not detected.
    bool isWaitingForTouchCancel { false };
#endif

    std::unique_ptr<PointerLockManager> pointerLockManager;

    Vector<CompletionHandler<void()>> nextPresentationUpdateCallbacks;
};

/**
 * WebKitWebViewBase:
 *
 * Internal base class.
 */

#if USE(GTK4)

#ifdef GTK_ACCESSIBILITY_ATSPI
static void webkitWebViewBaseAccessibleInterfaceInit(GtkAccessibleInterface*);

WEBKIT_DEFINE_TYPE_WITH_CODE(WebKitWebViewBase, webkit_web_view_base, GTK_TYPE_WIDGET,
    G_IMPLEMENT_INTERFACE(GTK_TYPE_ACCESSIBLE, webkitWebViewBaseAccessibleInterfaceInit))
#else
WEBKIT_DEFINE_TYPE(WebKitWebViewBase, webkit_web_view_base, GTK_TYPE_WIDGET)
#endif // GTK_ACCESSIBILITY_ATSPI

#else
WEBKIT_DEFINE_TYPE(WebKitWebViewBase, webkit_web_view_base, GTK_TYPE_CONTAINER)
#endif

#if ENABLE(FULLSCREEN_API)
static void webkitWebViewBaseDidEnterFullScreen(WebKitWebViewBase*);
static void webkitWebViewBaseDidExitFullScreen(WebKitWebViewBase*);
static void webkitWebViewBaseRequestExitFullScreen(WebKitWebViewBase*);
#endif

#if ENABLE(TOUCH_EVENTS)
static void webkitWebViewBaseCancelTouchSequences(WebKitWebViewBase*);
static void webkitWebViewBaseCancelTouchGesture(WebKitWebViewBase*, const GdkEvent*);
static void webkitWebViewBaseResetTouchClaimGesture(WebKitWebViewBase*);
#endif

#if USE(GTK4) && defined(GTK_ACCESSIBILITY_ATSPI)
static GtkAccessible* webkitWebViewBaseAccessibleGetFirstAccessibleChild(GtkAccessible* accessible)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(accessible);

    if (webView->priv->socketAccessible)
        return GTK_ACCESSIBLE(g_object_ref(webView->priv->socketAccessible.get()));

    if (auto* widget = gtk_widget_get_first_child(GTK_WIDGET(webView)))
        return GTK_ACCESSIBLE(g_object_ref(widget));

    return nullptr;
}

static void
webkitWebViewBaseAccessibleInterfaceInit(GtkAccessibleInterface* iface)
{
    iface->get_first_accessible_child = webkitWebViewBaseAccessibleGetFirstAccessibleChild;
}
#endif

static void refreshInternalScaling(WebKitWebViewBase* self)
{
    // We have for the moment settled on the scheme of entirely trusting
    // fontDPI to determine the overall page scaling of the web view, and not
    // performing any separate font scaling. The page scaling ensures the fonts
    // are the specified size, and scaling the entire page, as opposed to just
    // the fonts, ensures that the layout is self-consistent (i.e., that divs
    // or other boxes holding text won't find their contents overflowing or
    // wrapping weirdly.

    double newPageScale = WebCore::fontDPI() / 96.;

    // Adjust the page zoom if needed, updating the internal scale factor.
    if (std::abs(newPageScale / self->priv->pageScaleFactor - 1.) > 0.02) {
        auto* page = webkitWebViewBaseGetPage(self);
        page->setPageZoomFactor(page->pageZoomFactor() * newPageScale / self->priv->pageScaleFactor);
        self->priv->pageScaleFactor = newPageScale;
    }
}

static void webkitWebViewBaseUpdateDisplayID(WebKitWebViewBase* webViewBase, GdkMonitor* monitor)
{
    if (!monitor)
        return;

    RefPtr screen = ScreenManager::singleton().screen(monitor);
    if (!screen)
        return;

    auto displayID = screen->id();
    if (displayID == webViewBase->priv->displayID)
        return;

    webViewBase->priv->displayID = displayID;
    refreshInternalScaling(webViewBase);
    if (webViewBase->priv->pageProxy)
        webViewBase->priv->pageProxy->windowScreenDidChange(displayID);
}

void webkitWebViewBaseToplevelWindowIsActiveChanged(WebKitWebViewBase* webViewBase, bool isActive)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (isActive) {
        if (priv->activityState & ActivityState::WindowIsActive)
            return;
        priv->activityState.add(ActivityState::WindowIsActive);
#if USE(GTK4)
        if (priv->activityState & ActivityState::IsFocused)
            priv->inputMethodFilter.notifyFocusedIn();
#endif
    } else {
        if (!(priv->activityState & ActivityState::WindowIsActive))
            return;
        priv->activityState.remove(ActivityState::WindowIsActive);
#if USE(GTK4)
        if (priv->activityState & ActivityState::IsFocused)
            priv->inputMethodFilter.notifyFocusedOut();
#endif
    }
    priv->pageProxy->activityStateDidChange(ActivityState::WindowIsActive);
}

static void webkitWebViewBaseUpdateVisibility(WebKitWebViewBase* webViewBase)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    const bool isVisible = [&] {
        if (!gtk_widget_get_mapped(GTK_WIDGET(webViewBase)))
            return false;

        if (!priv->toplevelOnScreenWindow)
            return true;

        return priv->toplevelOnScreenWindow->isInMonitor()
            && !priv->toplevelOnScreenWindow->isMinimized()
            && !priv->toplevelOnScreenWindow->isSuspended();
    }();

    if (isVisible) {
        if (priv->activityState & ActivityState::IsVisible)
            return;

        priv->activityState.add(ActivityState::IsVisible);
    } else {
        if (!(priv->activityState & ActivityState::IsVisible))
            return;

        priv->activityState.remove(ActivityState::IsVisible);
    }
    priv->pageProxy->activityStateDidChange(ActivityState::IsVisible);
}

void webkitWebViewBaseToplevelWindowStateChanged(WebKitWebViewBase* webViewBase, uint32_t changedMask, uint32_t state)
{
#if ENABLE(FULLSCREEN_API)
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
#if USE(GTK4)
    bool changedFullscreen = changedMask & GDK_TOPLEVEL_STATE_FULLSCREEN;
    bool fullscreen = state & GDK_TOPLEVEL_STATE_FULLSCREEN;
#else
    bool changedFullscreen = changedMask & GDK_WINDOW_STATE_FULLSCREEN;
    bool fullscreen = state & GDK_WINDOW_STATE_FULLSCREEN;
#endif
    if (changedFullscreen) {
        switch (priv->fullScreenState) {
        case WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen:
            if (fullscreen)
                webkitWebViewBaseDidEnterFullScreen(webViewBase);
            break;
        case WebFullScreenManagerProxy::FullscreenState::ExitingFullscreen:
            if (!fullscreen)
                webkitWebViewBaseDidExitFullScreen(webViewBase);
            break;
        case WebFullScreenManagerProxy::FullscreenState::InFullscreen:
            if (!fullscreen && webkitWebViewBaseIsFullScreen(webViewBase))
                webkitWebViewBaseRequestExitFullScreen(webViewBase);
            break;
        case WebFullScreenManagerProxy::FullscreenState::NotInFullscreen:
            break;
        }
    }
#endif

#if USE(GTK4)
    bool changedMinimized = changedMask & GDK_TOPLEVEL_STATE_MINIMIZED;
#if GTK_CHECK_VERSION(4, 12, 0)
    bool changedSuspended = changedMask & GDK_TOPLEVEL_STATE_SUSPENDED;
#else
    bool changedSuspended = false;
#endif
#else
    bool changedMinimized = changedMask & GDK_WINDOW_STATE_ICONIFIED;
    bool changedSuspended = false;
#endif
    if (changedMinimized || changedSuspended)
        webkitWebViewBaseUpdateVisibility(webViewBase);
}

void webkitWebViewBaseToplevelWindowMonitorChanged(WebKitWebViewBase* webViewBase, GdkMonitor* monitor)
{
    webkitWebViewBaseUpdateVisibility(webViewBase);
    webkitWebViewBaseUpdateDisplayID(webViewBase, monitor);
}

static void webkitWebViewBaseSetToplevelOnScreenWindow(WebKitWebViewBase* webViewBase, ToplevelWindow* window)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->toplevelOnScreenWindow == window)
        return;

    if (priv->toplevelOnScreenWindow)
        priv->toplevelOnScreenWindow->removeWebView(webViewBase);

    priv->toplevelOnScreenWindow = window;

    OptionSet<ActivityState> flagsToUpdate;
    if (priv->toplevelOnScreenWindow) {
        priv->toplevelOnScreenWindow->addWebView(webViewBase);

        if (!(priv->activityState & ActivityState::IsInWindow)) {
            priv->activityState.add(ActivityState::IsInWindow);
            flagsToUpdate.add(ActivityState::IsInWindow);
        }

#if ENABLE(DEVELOPER_MODE)
        // Xvfb doesn't support toplevel focus, so gtk_window_is_active() always returns false. We consider
        // toplevel window to be always active since it's the only one.
        if (Display::singleton().isX11()) {
            if (!g_strcmp0(g_getenv("UNDER_XVFB"), "yes")) {
                priv->activityState.add(ActivityState::WindowIsActive);
                flagsToUpdate.add(ActivityState::WindowIsActive);
            }
        }
#endif

        if (priv->toplevelOnScreenWindow->isActive() && !(priv->activityState & ActivityState::WindowIsActive)) {
            priv->activityState.add(ActivityState::WindowIsActive);
            flagsToUpdate.add(ActivityState::WindowIsActive);
        }

        webkitWebViewBaseUpdateDisplayID(webViewBase, priv->toplevelOnScreenWindow->monitor());
    } else {
        if (priv->activityState & ActivityState::IsInWindow) {
            priv->activityState.remove(ActivityState::IsInWindow);
            flagsToUpdate.add(ActivityState::IsInWindow);
        }
        if (priv->activityState & ActivityState::WindowIsActive) {
            priv->activityState.remove(ActivityState::WindowIsActive);
            flagsToUpdate.add(ActivityState::IsInWindow);
        }
    }

    if (flagsToUpdate)
        priv->pageProxy->activityStateDidChange(flagsToUpdate);
}

static void webkitWebViewBaseRealize(GtkWidget* widget)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webView->priv;

#if USE(GTK4)
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->realize(widget);
#else
    gtk_widget_set_realized(widget, TRUE);

    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);

    GdkWindowAttr attributes;
    attributes.window_type = GDK_WINDOW_CHILD;
    attributes.x = allocation.x;
    attributes.y = allocation.y;
    attributes.width = allocation.width;
    attributes.height = allocation.height;
    attributes.wclass = GDK_INPUT_OUTPUT;
    attributes.visual = gtk_widget_get_visual(widget);
    attributes.event_mask = GDK_VISIBILITY_NOTIFY_MASK
        | GDK_EXPOSURE_MASK
        | GDK_BUTTON_PRESS_MASK
        | GDK_BUTTON_RELEASE_MASK
        | GDK_SCROLL_MASK
        | GDK_SMOOTH_SCROLL_MASK
        | GDK_POINTER_MOTION_MASK
        | GDK_ENTER_NOTIFY_MASK
        | GDK_LEAVE_NOTIFY_MASK
        | GDK_KEY_PRESS_MASK
        | GDK_KEY_RELEASE_MASK
        | GDK_BUTTON_MOTION_MASK
        | GDK_BUTTON1_MOTION_MASK
        | GDK_BUTTON2_MOTION_MASK
        | GDK_BUTTON3_MOTION_MASK
        | GDK_TOUCH_MASK;
    attributes.event_mask |= GDK_TOUCHPAD_GESTURE_MASK;

    gint attributesMask = GDK_WA_X | GDK_WA_Y | GDK_WA_VISUAL;

    GdkWindow* window = gdk_window_new(gtk_widget_get_parent_window(widget), &attributes, attributesMask);
    gtk_widget_set_window(widget, window);
    gdk_window_set_user_data(window, widget);

    if (priv->toplevelOnScreenWindow) {
        auto* monitor = gdk_display_get_monitor_at_window(gtk_widget_get_display(widget), window);
        webkitWebViewBaseUpdateDisplayID(webView, monitor);
    }
#endif

    auto* imContext = priv->inputMethodFilter.context();
    if (WEBKIT_IS_INPUT_METHOD_CONTEXT_IMPL_GTK(imContext))
        webkitInputMethodContextImplGtkSetClientWidget(WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(imContext), widget);

    if (priv->acceleratedBackingStore)
        priv->acceleratedBackingStore->realize();
}

static void webkitWebViewBaseUnrealize(GtkWidget* widget)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(widget);

    auto* imContext = webView->priv->inputMethodFilter.context();
    if (WEBKIT_IS_INPUT_METHOD_CONTEXT_IMPL_GTK(imContext))
        webkitInputMethodContextImplGtkSetClientWidget(WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(imContext), nullptr);

    if (webView->priv->acceleratedBackingStore)
        webView->priv->acceleratedBackingStore->unrealize();

    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->unrealize(widget);
}

#if !USE(GTK4)
static bool webkitWebViewChildIsInternalWidget(WebKitWebViewBase* webViewBase, GtkWidget* widget)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    return widget == priv->inspectorView || widget == priv->dialog || widget == priv->keyBindingTranslator.widget();
}

static void webkitWebViewBaseContainerAdd(GtkContainer* container, GtkWidget* widget)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(container);
    WebKitWebViewBasePrivate* priv = webView->priv;

    // Internal widgets like the web inspector and authentication dialog have custom
    // allocations so we don't need to add them to our list of children.
    if (!webkitWebViewChildIsInternalWidget(webView, widget)) {
        GtkAllocation childAllocation;
        gtk_widget_get_allocation(widget, &childAllocation);
        priv->children.set(widget, childAllocation);
    }

    gtk_widget_set_parent(widget, GTK_WIDGET(container));
}
#endif

void webkitWebViewBaseAddDialog(WebKitWebViewBase* webViewBase, GtkWidget* dialog)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
#if ENABLE(TOUCH_EVENTS)
    // webkitWebViewBaseTouchEvent() stops handling events once the dialog is up, so the
    // sequences that are active right now would never be taken out of the map again.
    webkitWebViewBaseCancelTouchSequences(webViewBase);
    webkitWebViewBaseResetTouchClaimGesture(webViewBase);
#endif
    priv->dialog = dialog;
    gtk_widget_set_parent(dialog, GTK_WIDGET(webViewBase));
    gtk_widget_show(dialog);

#if USE(GTK4)
    g_signal_connect_object(dialog, "notify::parent", G_CALLBACK(+[](GObject*, GParamSpec*, WebKitWebViewBase* webViewBase) {
        webViewBase->priv->dialog = nullptr;
    }), webViewBase, static_cast<GConnectFlags>(0));
#endif

    // We need to draw the shadow over the widget.
    gtk_widget_queue_draw(GTK_WIDGET(webViewBase));
}

#if !USE(GTK4)
static void webkitWebViewBaseContainerRemove(GtkContainer* container, GtkWidget* widget)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(container);
    WebKitWebViewBasePrivate* priv = webView->priv;
    GtkWidget* widgetContainer = GTK_WIDGET(container);

    gboolean wasVisible = gtk_widget_get_visible(widget);
    gtk_widget_unparent(widget);

    if (priv->inspectorView == widget) {
        priv->inspectorView = 0;
        priv->inspectorViewSize = 0;
    } else if (priv->dialog == widget) {
        priv->dialog = nullptr;
        if (gtk_widget_get_visible(widgetContainer))
            gtk_widget_grab_focus(widgetContainer);
    } else if (priv->keyBindingTranslator.widget() == widget)
        priv->keyBindingTranslator.invalidate();
    else {
        ASSERT(priv->children.contains(widget));
        priv->children.remove(widget);
    }
    if (wasVisible && gtk_widget_get_visible(widgetContainer))
        gtk_widget_queue_resize(widgetContainer);
}

static void webkitWebViewBaseContainerForall(GtkContainer* container, gboolean includeInternals, GtkCallback callback, gpointer callbackData)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(container);
    WebKitWebViewBasePrivate* priv = webView->priv;

    for (const auto& child : copyToVector(priv->children.keys())) {
        if (priv->children.contains(child))
            (*callback)(child, callbackData);
    }

    if (includeInternals && priv->keyBindingTranslator.widget())
        (*callback)(priv->keyBindingTranslator.widget(), callbackData);

    if (includeInternals && priv->inspectorView)
        (*callback)(priv->inspectorView, callbackData);

    if (includeInternals && priv->dialog)
        (*callback)(priv->dialog, callbackData);
}

void webkitWebViewBaseChildMoveResize(WebKitWebViewBase* webView, GtkWidget* child, const IntRect& childRect)
{
    const IntRect& geometry = webView->priv->children.get(child);
    if (geometry == childRect)
        return;

    webView->priv->children.set(child, childRect);
    gtk_widget_queue_resize_no_redraw(GTK_WIDGET(webView));
}
#endif

void webkitWebViewBaseAddWebInspector(WebKitWebViewBase* webViewBase, GtkWidget* inspector, AttachmentSide attachmentSide)
{
    if (webViewBase->priv->inspectorView == inspector && webViewBase->priv->inspectorAttachmentSide == attachmentSide)
        return;

    webViewBase->priv->inspectorAttachmentSide = attachmentSide;

    if (webViewBase->priv->inspectorView == inspector) {
        gtk_widget_queue_resize(GTK_WIDGET(webViewBase));
        return;
    }

    webViewBase->priv->inspectorView = inspector;
    gtk_widget_set_parent(inspector, GTK_WIDGET(webViewBase));
}

void webkitWebViewBaseRemoveWebInspector(WebKitWebViewBase* webViewBase, GtkWidget* inspector)
{
    if (webViewBase->priv->inspectorView != inspector)
        return;

#if USE(GTK4)
    g_clear_pointer(&webViewBase->priv->inspectorView, gtk_widget_unparent);
#else
    gtk_container_remove(GTK_CONTAINER(webViewBase), inspector);
#endif
}

#if GTK_CHECK_VERSION(3, 24, 0)
static void webkitWebViewBaseCompleteEmojiChooserRequest(WebKitWebViewBase* webView, String&& text)
{
    if (auto completionHandler = std::exchange(webView->priv->emojiChooserCompletionHandler, nullptr))
        completionHandler(WTF::move(text));
}
#endif

static void webkitWebViewBaseNextPresentationUpdateFrame(WebKitWebViewBase* webViewBase)
{
    auto* priv = webViewBase->priv;
    while (!priv->nextPresentationUpdateCallbacks.isEmpty()) {
        auto callback = priv->nextPresentationUpdateCallbacks.takeLast();
        callback();
    }
}

static void webkitWebViewBaseDispose(GObject* gobject)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(gobject);
    webkitWebViewBaseNextPresentationUpdateFrame(webView);
#if USE(GTK4)
    g_clear_pointer(&webView->priv->dialog, gtk_widget_unparent);
    webkitWebViewBaseRemoveWebInspector(webView, webView->priv->inspectorView);
    if (auto* widget = webView->priv->keyBindingTranslator.widget())
        gtk_widget_unparent(widget);
    g_clear_pointer(&webView->priv->emojiChooser, gtk_widget_unparent);
#else
    g_clear_pointer(&webView->priv->dialog, gtk_widget_destroy);
    if (webView->priv->accessible)
        webkitWebViewAccessibleSetWebView(WEBKIT_WEB_VIEW_ACCESSIBLE(webView->priv->accessible.get()), nullptr);
#endif

    SystemSettings::singleton().removeObserver(webView);
    webkitWebViewBaseSetToplevelOnScreenWindow(webView, nullptr);
#if GTK_CHECK_VERSION(3, 24, 0)
    webkitWebViewBaseCompleteEmojiChooserRequest(webView, String { emptyString() });
#endif
    if (webView->priv->pointerLockManager) {
        webView->priv->pointerLockManager->unlock();
        webView->priv->pointerLockManager = nullptr;
    }
    webView->priv->inputMethodFilter.setContext(nullptr);
    if (RefPtr controller = std::exchange(webView->priv->viewGestureController, nullptr))
        controller->cancelSwipe();
    webView->priv->pageProxy->close();
    webView->priv->acceleratedBackingStore = nullptr;
#if ENABLE(FULLSCREEN_API)
    webView->priv->sleepDisabler = nullptr;
#endif
    webView->priv->keyBindingTranslator.invalidate();
    G_OBJECT_CLASS(webkit_web_view_base_parent_class)->dispose(gobject);
}

#if USE(GTK4)
static void webkitWebViewBaseSnapshot(GtkWidget* widget, GtkSnapshot* snapshot)
{
    FloatSize widgetSize(gtk_widget_get_width(widget), gtk_widget_get_height(widget));
    if (widgetSize.isEmpty())
        return;

    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    auto* drawingArea = static_cast<DrawingAreaProxyCoordinatedGraphics*>(webViewBase->priv->pageProxy->drawingArea());
    if (!drawingArea)
        return;

    bool notifyNextPresentationUpdate = false;
    auto* pageSnapshot = gtk_snapshot_new();
    if (!webViewBase->priv->isBlank)
        notifyNextPresentationUpdate = webViewBase->priv->acceleratedBackingStore->snapshot(pageSnapshot);

    if (auto* pageRenderNode = gtk_snapshot_free_to_node(pageSnapshot)) {
        bool showingNavigationSnapshot = webViewBase->priv->pageProxy->isShowingNavigationGestureSnapshot();
        auto* controller = webkitWebViewBaseViewGestureController(webViewBase);
        if (showingNavigationSnapshot && controller)
            controller->snapshot(snapshot, pageRenderNode);
        else
            gtk_snapshot_append_node(snapshot, pageRenderNode);

        gsk_render_node_unref(pageRenderNode);
    }

    if (webViewBase->priv->inspectorView)
        gtk_widget_snapshot_child(widget, webViewBase->priv->inspectorView, snapshot);

    if (webViewBase->priv->dialog)
        gtk_widget_snapshot_child(widget, webViewBase->priv->dialog, snapshot);

    if (notifyNextPresentationUpdate)
        webkitWebViewBaseNextPresentationUpdateFrame(webViewBase);
}
#else
static gboolean webkitWebViewBaseDraw(GtkWidget* widget, cairo_t* cr)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    auto* drawingArea = static_cast<DrawingAreaProxyCoordinatedGraphics*>(webViewBase->priv->pageProxy->drawingArea());
    if (!drawingArea)
        return FALSE;

    GdkRectangle clipRect;
    if (!gdk_cairo_get_clip_rectangle(cr, &clipRect))
        return FALSE;

    bool notifyNextPresentationUpdate = false;
    if (!webViewBase->priv->isBlank) {
        bool showingNavigationSnapshot = webViewBase->priv->pageProxy->isShowingNavigationGestureSnapshot();
        if (showingNavigationSnapshot)
            cairo_push_group(cr);

        ASSERT(webViewBase->priv->acceleratedBackingStore);
        notifyNextPresentationUpdate = webViewBase->priv->acceleratedBackingStore->paint(cr, clipRect);

        if (showingNavigationSnapshot) {
            RefPtr<cairo_pattern_t> group = adoptRef(cairo_pop_group(cr));
            if (auto* controller = webkitWebViewBaseViewGestureController(webViewBase))
                controller->draw(cr, group.get());
        }
    }

    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->draw(widget, cr);

    if (notifyNextPresentationUpdate)
        webkitWebViewBaseNextPresentationUpdateFrame(webViewBase);

    return FALSE;
}
#endif

#if !USE(GTK4)
static void webkitWebViewBaseChildAllocate(GtkWidget* child, gpointer userData)
{
    if (!gtk_widget_get_visible(child))
        return;

    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(userData);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    const IntRect& geometry = priv->children.get(child);
    if (geometry.isEmpty())
        return;

    GtkAllocation childAllocation = geometry;
    gtk_widget_size_allocate(child, &childAllocation);
    priv->children.set(child, IntRect());
}
#endif

static void webkitWebViewBaseSetSize(WebKitWebViewBase* webViewBase, const IntSize& size)
{
    auto* priv = webViewBase->priv;
    priv->viewSize = size;
    if (auto* drawingArea = static_cast<DrawingAreaProxyCoordinatedGraphics*>(priv->pageProxy->drawingArea()))
        drawingArea->setSize(priv->viewSize);
}

#if USE(GTK4)
static void webkitWebViewBaseSizeAllocate(GtkWidget* widget, int width, int height, int baseline)
#else
static void webkitWebViewBaseSizeAllocate(GtkWidget* widget, GtkAllocation* allocation)
#endif
{
#if USE(GTK4)
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->size_allocate(widget, width, height, baseline);
    GtkAllocation allocationStack = { 0, 0, width, height };
    GtkAllocation* allocation = &allocationStack;
#else
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->size_allocate(widget, allocation);
#endif

    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
#if !USE(GTK4)
    gtk_container_foreach(GTK_CONTAINER(webViewBase), webkitWebViewBaseChildAllocate, webViewBase);
#endif

    IntRect viewRect(allocation->x, allocation->y, allocation->width, allocation->height);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->inspectorView) {
        GtkAllocation childAllocation = viewRect;

        if (priv->inspectorAttachmentSide == AttachmentSide::Bottom) {
            int inspectorViewHeight = std::min(static_cast<int>(priv->inspectorViewSize), allocation->height);
            childAllocation.x = 0;
            childAllocation.y = allocation->height - inspectorViewHeight;
            childAllocation.height = inspectorViewHeight;
            viewRect.setHeight(std::max(allocation->height - inspectorViewHeight, 1));
        } else {
            int inspectorViewWidth = std::min(static_cast<int>(priv->inspectorViewSize), allocation->width);
            childAllocation.y = 0;
            childAllocation.x = allocation->width - inspectorViewWidth;
            childAllocation.width = inspectorViewWidth;
            viewRect.setWidth(std::max(allocation->width - inspectorViewWidth, 1));
        }

        gtk_widget_size_allocate(priv->inspectorView, &childAllocation);
    }

    // The dialogs are centered in the view rect, which means that it
    // never overlaps the web inspector. Thus, we need to calculate the allocation here
    // after calculating the inspector allocation.
    if (priv->dialog) {
        GtkRequisition minimumSize;
        gtk_widget_get_preferred_size(priv->dialog, &minimumSize, nullptr);

        GtkAllocation childAllocation = { 0, 0, std::max(minimumSize.width, viewRect.width()), std::max(minimumSize.height, viewRect.height()) };
        gtk_widget_size_allocate(priv->dialog, &childAllocation);
    }

#if USE(GTK4)
    for (auto* child = gtk_widget_get_first_child(widget); child; child = gtk_widget_get_next_sibling(child)) {
        if (GTK_IS_POPOVER(child))
            gtk_popover_present(GTK_POPOVER(child));
    }
#endif

    webkitWebViewBaseSetSize(webViewBase, viewRect.size());
}

#if USE(GTK4)
static void webkitWebViewBaseMeasure(GtkWidget* widget, GtkOrientation orientation, int, int* minimumSize, int* naturalSize, int*, int*)
{
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;
    switch (orientation) {
    case GTK_ORIENTATION_HORIZONTAL:
        *naturalSize = priv->contentsSize.width();
        break;
    case GTK_ORIENTATION_VERTICAL:
        *naturalSize = priv->contentsSize.height();
        break;
    }

    *minimumSize = 0;
}
#else
static void webkitWebViewBaseGetPreferredWidth(GtkWidget* widget, gint* minimumSize, gint* naturalSize)
{
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;
    *minimumSize = 0;
    *naturalSize = priv->contentsSize.width();
}

static void webkitWebViewBaseGetPreferredHeight(GtkWidget* widget, gint* minimumSize, gint* naturalSize)
{
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;
    *minimumSize = 0;
    *naturalSize = priv->contentsSize.height();
}
#endif

static void webkitWebViewBaseMap(GtkWidget* widget)
{
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->map(widget);

    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->viewSize.isEmpty()) {
        auto size = webkitWebViewBaseGetViewSize(webViewBase);
        if (!size.isEmpty())
            webkitWebViewBaseSetSize(webViewBase, size);
    }

    webkitWebViewBaseUpdateVisibility(webViewBase);
}

static void webkitWebViewBaseUnmap(GtkWidget* widget)
{
#if ENABLE(TOUCH_EVENTS)
    // GTK doesn't deliver GDK_TOUCH_END for the sequences that are still active when the
    // widget is unmapped, so cancel them here, while the widget is still mapped and rooted.
    webkitWebViewBaseCancelTouchSequences(WEBKIT_WEB_VIEW_BASE(widget));
    webkitWebViewBaseResetTouchClaimGesture(WEBKIT_WEB_VIEW_BASE(widget));
#endif

    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->unmap(widget);

    webkitWebViewBaseUpdateVisibility(WEBKIT_WEB_VIEW_BASE(widget));
}

static bool shouldForwardKeyEvent(WebKitWebViewBase* webViewBase, GdkEvent* event)
{
#if USE(GTK4)
    return event && webViewBase->priv->keyEventsToPropagate.removeFirst(event);
#else
    return std::exchange(webViewBase->priv->shouldForwardNextKeyEvent, false);
#endif
}

static bool shouldForwardWheelEvent(WebKitWebViewBase* webViewBase, GdkEvent* event)
{
#if USE(GTK4)
    if (!event || webViewBase->priv->wheelEventsToPropagate.isEmpty())
        return false;
    if (gdk_event_get_event_type(event) != GDK_TOUCHPAD_HOLD) {
        // Some events that were meant for delayed propagation may have been coalesced/compressed by GDK into the current event:
        // https://docs.gtk.org/gtk4/migrating-3to4.html#adapt-to-gdkevent-api-changes
        // There's no way to both propagate and stop the current event, so just clear out these obsolete events from the to-be-propagated vector.
        unsigned length = 0;
        GUniquePtr<GdkTimeCoord, GFreeDeleter<GdkTimeCoord>> history(gdk_event_get_history(event, &length));
        if (history.get()) {
            // The last entry in the history is the current event time, so ignore that.
            if (length > 0)
                length--;
            for (const auto& item : unsafeMakeSpan(history.get(), length)) {
                auto oldTime = item.time;
                webViewBase->priv->wheelEventsToPropagate.removeAllMatching([&oldTime] (GRefPtr<GdkEvent>& current) {
                    return gdk_event_get_time(current.get()) == oldTime;
                });
            }
        }
    }
    return webViewBase->priv->wheelEventsToPropagate.removeFirst(event);
#else
    return std::exchange(webViewBase->priv->shouldForwardNextWheelEvent, false);
#endif
}

#if !USE(GTK4)
static gboolean webkitWebViewBaseFocusInEvent(GtkWidget* widget, GdkEventFocus* event)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    webkitWebViewBaseSetFocus(webViewBase, true);
    webViewBase->priv->inputMethodFilter.notifyFocusedIn();

    return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->focus_in_event(widget, event);
}

static gboolean webkitWebViewBaseFocusOutEvent(GtkWidget* widget, GdkEventFocus* event)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    webkitWebViewBaseSetFocus(webViewBase, false);
    webViewBase->priv->inputMethodFilter.notifyFocusedOut();

    return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->focus_out_event(widget, event);
}

static gboolean webkitWebViewBaseKeyPressEvent(GtkWidget* widget, GdkEventKey* keyEvent)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    // Since WebProcess key event handling is not synchronous, handle the event in two passes.
    // When WebProcess processes the input event, it will call PageClientImpl::doneWithKeyEvent
    // with event handled status which determines whether to pass the input event to parent or not
    // using webkitWebViewBasePropagateKeyEvent().
    if (shouldForwardKeyEvent(webViewBase, reinterpret_cast<GdkEvent*>(keyEvent)))
        return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->key_press_event(widget, keyEvent);

    guint16 keyCode;
    gdk_event_get_keycode(reinterpret_cast<GdkEvent*>(keyEvent), &keyCode);
    bool isAutoRepeat = priv->keyAutoRepeatHandler.keyPress(keyCode);

    GdkModifierType state;
    guint keyval;
    gdk_event_get_state(reinterpret_cast<GdkEvent*>(keyEvent), &state);
    gdk_event_get_keyval(reinterpret_cast<GdkEvent*>(keyEvent), &keyval);

#if ENABLE(DEVELOPER_MODE) && OS(LINUX)
    if ((state & GDK_CONTROL_MASK) && (state & GDK_SHIFT_MASK) && keyval == GDK_KEY_G) {
        auto& preferences = priv->pageProxy->preferences();
        preferences.setResourceUsageOverlayVisible(!preferences.resourceUsageOverlayVisible());
        return GDK_EVENT_STOP;
    }
#endif

    if (priv->dialog)
        return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->key_press_event(widget, keyEvent);

#if ENABLE(FULLSCREEN_API)
    if (webkitWebViewBaseIsFullScreen(webViewBase)) {
        switch (keyval) {
        case GDK_KEY_Escape:
        case GDK_KEY_f:
        case GDK_KEY_F:
            webkitWebViewBaseRequestExitFullScreen(webViewBase);
            return GDK_EVENT_STOP;
        default:
            break;
        }
    }
#endif

    auto filterResult = priv->inputMethodFilter.filterKeyEvent(reinterpret_cast<GdkEvent*>(keyEvent));
    if (!filterResult.handled) {
        priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent::create(reinterpret_cast<GdkEvent*>(keyEvent), filterResult.keyText, isAutoRepeat,
            priv->keyBindingTranslator.commandsForKeyEvent(keyEvent)));
    }

    return GDK_EVENT_STOP;
}

static gboolean webkitWebViewBaseKeyReleaseEvent(GtkWidget* widget, GdkEventKey* keyEvent)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    priv->keyAutoRepeatHandler.keyRelease();

    if (!priv->inputMethodFilter.filterKeyEvent(reinterpret_cast<GdkEvent*>(keyEvent)).handled)
        priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent::create(reinterpret_cast<GdkEvent*>(keyEvent), { }, false, { }));

    return GDK_EVENT_STOP;
}
#endif

#if USE(GTK4)
static void webkitWebViewBaseFocusEnter(WebKitWebViewBase* webViewBase, GtkEventController*)
{
    webkitWebViewBaseSetFocus(webViewBase, true);
    webViewBase->priv->inputMethodFilter.notifyFocusedIn();
}

static void webkitWebViewBaseFocusLeave(WebKitWebViewBase* webViewBase, GtkEventController*)
{
    webkitWebViewBaseSetFocus(webViewBase, false);
    webViewBase->priv->inputMethodFilter.notifyFocusedOut();
}

static gboolean webkitWebViewBaseKeyPressed(WebKitWebViewBase* webViewBase, unsigned keyval, unsigned, GdkModifierType state, GtkEventController* controller)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    auto* event = gtk_event_controller_get_current_event(controller);

    // Since WebProcess key event handling is not synchronous, handle the event in two passes.
    // When WebProcess processes the input event, it will call PageClientImpl::doneWithKeyEvent
    // with event handled status which determines whether to pass the input event to parent or not
    // using gdk_display_put_event().
    if (shouldForwardKeyEvent(webViewBase, event))
        return GDK_EVENT_PROPAGATE;

    bool isAutoRepeat = priv->keyAutoRepeatHandler.keyPress(gdk_key_event_get_keycode(event));

#if ENABLE(DEVELOPER_MODE) && OS(LINUX)
    if ((state & GDK_CONTROL_MASK) && (state & GDK_SHIFT_MASK) && keyval == GDK_KEY_G) {
        auto& preferences = priv->pageProxy->preferences();
        preferences.setResourceUsageOverlayVisible(!preferences.resourceUsageOverlayVisible());
        return GDK_EVENT_STOP;
    }
#endif

    if (priv->dialog)
        return gtk_event_controller_key_forward(GTK_EVENT_CONTROLLER_KEY(controller), priv->dialog);

#if ENABLE(FULLSCREEN_API)
    if (webkitWebViewBaseIsFullScreen(webViewBase)) {
        switch (keyval) {
        case GDK_KEY_Escape:
        case GDK_KEY_f:
        case GDK_KEY_F:
            webkitWebViewBaseRequestExitFullScreen(webViewBase);
            return GDK_EVENT_STOP;
        default:
            break;
        }
    }
#endif

    auto filterResult = priv->inputMethodFilter.filterKeyEvent(event);
    if (!filterResult.handled) {
        priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent::create(event, filterResult.keyText, isAutoRepeat,
            priv->keyBindingTranslator.commandsForKeyEvent(GTK_EVENT_CONTROLLER_KEY(controller))));
    }

    return GDK_EVENT_STOP;
}

static void webkitWebViewBaseKeyReleased(WebKitWebViewBase* webViewBase, unsigned, unsigned, GdkModifierType, GtkEventController* controller)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    priv->keyAutoRepeatHandler.keyRelease();

    auto* event = gtk_event_controller_get_current_event(controller);
    if (!priv->inputMethodFilter.filterKeyEvent(event).handled)
        priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent::create(event, { }, false, { }));
}
#endif

#if !USE(GTK4)
static void webkitWebViewBaseHandleMouseEvent(WebKitWebViewBase* webViewBase, GdkEvent* event)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    ASSERT(!priv->dialog);

    int clickCount = 0;
    std::optional<FloatSize> movementDelta;
    GdkEventType eventType = gdk_event_get_event_type(event);
    switch (eventType) {
    case GDK_BUTTON_PRESS:
    case GDK_2BUTTON_PRESS:
    case GDK_3BUTTON_PRESS: {
        // For double and triple clicks GDK sends both a normal button press event
        // and a specific type (like GDK_2BUTTON_PRESS). If we detect a special press
        // coming up, ignore this event as it certainly generated the double or triple
        // click. The consequence of not eating this event is two DOM button press events
        // are generated.
        GUniquePtr<GdkEvent> nextEvent(gdk_event_peek());
        if (nextEvent && (nextEvent->any.type == GDK_2BUTTON_PRESS || nextEvent->any.type == GDK_3BUTTON_PRESS))
            return;

        priv->inputMethodFilter.cancelComposition();

#if ENABLE(CONTEXT_MENUS)
        guint button;
        gdk_event_get_button(event, &button);
        // If it's a right click event save it as a possible context menu event.
        if (button == GDK_BUTTON_SECONDARY)
            priv->contextMenuEvent.reset(gdk_event_copy(event));
#endif // ENABLE(CONTEXT_MENUS)

        clickCount = priv->clickCounter.currentClickCountForGdkButtonEvent(event);
    }
        [[fallthrough]];
    case GDK_BUTTON_RELEASE:
        gtk_widget_grab_focus(GTK_WIDGET(webViewBase));
        break;
    case GDK_MOTION_NOTIFY:
        // Pointer Lock. 7.1 Attributes: movementX/Y must be updated regardless of pointer lock state.
        if (priv->lastMotionEvent)
            movementDelta = priv->lastMotionEvent->delta(event);
        priv->lastMotionEvent = MotionEvent(GTK_WIDGET(webViewBase), event);
        break;
    case GDK_ENTER_NOTIFY:
    case GDK_LEAVE_NOTIFY:
        break;
    default:
        ASSERT_NOT_REACHED();
    }

    priv->pageProxy->handleMouseEvent(NativeWebMouseEvent::create(event, clickCount, movementDelta));
}

static gboolean webkitWebViewBaseButtonPressEvent(GtkWidget* widget, GdkEventButton* event)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    if (priv->dialog)
        return GDK_EVENT_STOP;

    if (gdk_device_get_source(gdk_event_get_source_device(reinterpret_cast<GdkEvent*>(event))) == GDK_SOURCE_TOUCHSCREEN)
        return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->button_press_event(widget, event);

    webkitWebViewBaseHandleMouseEvent(webViewBase, reinterpret_cast<GdkEvent*>(event));

    return GDK_EVENT_STOP;
}

static gboolean webkitWebViewBaseButtonReleaseEvent(GtkWidget* widget, GdkEventButton* event)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    if (priv->dialog)
        return GDK_EVENT_STOP;
    if (gdk_device_get_source(gdk_event_get_source_device(reinterpret_cast<GdkEvent*>(event))) == GDK_SOURCE_TOUCHSCREEN)
        return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->button_release_event(widget, event);

    webkitWebViewBaseHandleMouseEvent(webViewBase, reinterpret_cast<GdkEvent*>(event));

    return GDK_EVENT_STOP;
}
#endif

#if USE(GTK4)
static void webkitWebViewBaseButtonPressed(WebKitWebViewBase* webViewBase, int clickCount, double x, double y, GtkGesture* gesture)
{
    if (gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(gesture)))
        return;
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

    if (clickCount == 1)
        priv->inputMethodFilter.cancelComposition();
    gtk_widget_grab_focus(GTK_WIDGET(webViewBase));

    auto* sequence = gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(gesture));
    gtk_gesture_set_sequence_state(gesture, sequence, GTK_EVENT_SEQUENCE_CLAIMED);

    auto* event = gtk_gesture_get_last_event(gesture, sequence);

#if ENABLE(CONTEXT_MENUS)
    auto button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));

    // If it's a right click event save it as a possible context menu event.
    if (button == GDK_BUTTON_SECONDARY)
        priv->contextMenuEvent = event;
#endif

    priv->pageProxy->handleMouseEvent(NativeWebMouseEvent::create(event, DoublePoint(x, y), clickCount, std::nullopt));
}

static void webkitWebViewBaseButtonReleased(WebKitWebViewBase* webViewBase, int clickCount, double x, double y, GtkGesture* gesture)
{
    if (gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(gesture)))
        return;
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

    gtk_widget_grab_focus(GTK_WIDGET(webViewBase));

    auto* sequence = gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(gesture));
    gtk_gesture_set_sequence_state(gesture, sequence, GTK_EVENT_SEQUENCE_CLAIMED);

    priv->pageProxy->handleMouseEvent(NativeWebMouseEvent::create(gtk_gesture_get_last_event(gesture, sequence), DoublePoint(x, y), clickCount, std::nullopt));
}
#endif

static bool shouldInvertDirectionForScrollEvent(WebHitTestResultData::IsScrollbar isScrollbar, bool isShiftPressed)
{
    // Shift+Wheel scrolls in the perpendicular direction, unless we are over a scrollbar
    // in which case we always want to follow the scrollbar direction.
    switch (isScrollbar) {
    case WebHitTestResultData::IsScrollbar::No:
        return isShiftPressed;
    case WebHitTestResultData::IsScrollbar::Horizontal:
        return true;
    case WebHitTestResultData::IsScrollbar::Vertical:
        return false;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

#if !USE(GTK4)
static gboolean webkitWebViewBaseScrollEvent(GtkWidget* widget, GdkEventScroll* eventScroll)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    auto* event = reinterpret_cast<GdkEvent*>(eventScroll);
    if (shouldForwardWheelEvent(webViewBase, event))
        return GDK_EVENT_PROPAGATE;

    if (priv->dialog)
        return GDK_EVENT_PROPAGATE;

    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase);
    if (controller && controller->isSwipeGestureEnabled()) {
        double deltaX, deltaY;
        gdk_event_get_scroll_deltas(event, &deltaX, &deltaY);
        FloatSize delta(deltaX, deltaY);

        int32_t eventTime = static_cast<int32_t>(gdk_event_get_time(event));

        GdkDevice* device = gdk_event_get_source_device(event);
        GdkInputSource source = gdk_device_get_source(device);

        bool isEnd = !!gdk_event_is_scroll_stop_event(event);

        PlatformGtkScrollData scrollData = { .delta = delta, .eventTime = eventTime, .source = source, .isEnd = isEnd };
        if (controller->handleScrollWheelEvent(&scrollData))
            return GDK_EVENT_STOP;
    }

    auto phase = gdk_event_is_scroll_stop_event(event) ? WebWheelEvent::Phase::Ended : WebWheelEvent::Phase::Changed;
    double x, y;
    gdk_event_get_coords(event, &x, &y);
    IntPoint position(clampTo<int>(x), clampTo<int>(y));
    double xRoot, yRoot;
    gdk_event_get_root_coords(event, &xRoot, &yRoot);
    IntPoint globalPosition(clampTo<int>(xRoot), clampTo<int>(yRoot));

    bool hasPreciseScrollingDeltas = false;
    FloatSize wheelTicks;
    GdkScrollDirection direction;
    if (!gdk_event_get_scroll_direction(event, &direction)) {
        direction = GDK_SCROLL_SMOOTH;
        double deltaX, deltaY;
        if (gdk_event_get_scroll_deltas(event, &deltaX, &deltaY)) {
            wheelTicks = FloatSize(-deltaX, -deltaY);
            if (auto* device = gdk_event_get_source_device(event))
                hasPreciseScrollingDeltas = gdk_device_get_source(device) != GDK_SOURCE_MOUSE;
        }
    }

    switch (direction) {
    case GDK_SCROLL_UP:
        wheelTicks = FloatSize(0, 1);
        break;
    case GDK_SCROLL_LEFT:
        wheelTicks = FloatSize(1, 0);
        break;
    case GDK_SCROLL_DOWN:
        wheelTicks = FloatSize(0, -1);
        break;
    case GDK_SCROLL_RIGHT:
        wheelTicks = FloatSize(-1, 0);
        break;
    case GDK_SCROLL_SMOOTH:
        break;
    }

    float stepX, stepY;
    if (hasPreciseScrollingDeltas)
        stepX = stepY = static_cast<float>(Scrollbar::pixelsPerLineStep());
    else {
        stepX = wheelTicks.width() ? static_cast<float>(Scrollbar::pixelsPerLineStep(priv->viewSize.width())) : 0;
        stepY = wheelTicks.height() ? static_cast<float>(Scrollbar::pixelsPerLineStep(priv->viewSize.height())) : 0;
    }

    if (shouldInvertDirectionForScrollEvent(priv->mouseIsOverScrollbar, eventScroll->state & GDK_SHIFT_MASK)) {
        wheelTicks = wheelTicks.transposedSize();
        std::swap(stepX, stepY);
    }

    FloatSize delta = wheelTicks.scaled(stepX, stepY);

    priv->pageProxy->handleNativeWheelEvent(NativeWebWheelEvent::create(event, position, globalPosition, delta, wheelTicks, phase, WebWheelEvent::Phase::None, hasPreciseScrollingDeltas));

    return GDK_EVENT_STOP;
}
#endif

#if USE(GTK4)
static gboolean handleScroll(WebKitWebViewBase* webViewBase, double deltaX, double deltaY, bool isEnd, GtkEventController* eventController)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return GDK_EVENT_PROPAGATE;

    // With old versions of libinput, event can be null for synthesized scroll-end events.
    auto* event = gtk_event_controller_get_current_event(eventController);
    if (shouldForwardWheelEvent(webViewBase, event)) {
        // If we're not handling a scroll-end event, but it is a stop-scroll-event, we're going to see the event again.
        if (!isEnd && gdk_event_is_scroll_stop_event(event))
            priv->wheelEventsToPropagate.append(event);
        return GDK_EVENT_PROPAGATE;
    }

    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase);
    if (controller && controller->isSwipeGestureEnabled()) {
        FloatSize delta(deltaX, deltaY);

        int32_t eventTime = static_cast<int32_t>(gtk_event_controller_get_current_event_time(eventController));

        GdkDevice* device = gtk_event_controller_get_current_event_device(eventController);
        // We only have hold events on touchpads, so assume one if we get no event.
        GdkInputSource source = device ? gdk_device_get_source(device) : GDK_SOURCE_TOUCHPAD;

        PlatformGtkScrollData scrollData = { .delta = delta, .eventTime = eventTime, .source = source, .isEnd = isEnd };
        if (controller->handleScrollWheelEvent(&scrollData))
            return GDK_EVENT_STOP;
    }

    if (!event)
        return GDK_EVENT_PROPAGATE;

    auto phase = gdk_event_get_event_type(event) != GDK_SCROLL || gdk_scroll_event_is_stop(event) ? WebWheelEvent::Phase::Ended : WebWheelEvent::Phase::Changed;
    IntPoint position;
    if (priv->lastMotionEvent)
        position = IntPoint(priv->lastMotionEvent->position);

    bool hasPreciseScrollingDeltas = false;
#if GTK_CHECK_VERSION(4, 7, 0)
    hasPreciseScrollingDeltas = gdk_event_get_event_type(event) != GDK_SCROLL || gdk_scroll_event_get_unit(event) != GDK_SCROLL_UNIT_WHEEL;
#else
    if (gdk_scroll_event_get_direction(event) == GDK_SCROLL_SMOOTH) {
        if (auto* device = gdk_event_get_source_device(event))
            hasPreciseScrollingDeltas = gdk_device_get_source(device) != GDK_SOURCE_MOUSE;
    }
#endif

    FloatSize wheelTicks(-deltaX, -deltaY);
    float stepX = wheelTicks.width() ? static_cast<float>(Scrollbar::pixelsPerLineStep(priv->viewSize.width())) : 0;
    float stepY = wheelTicks.height() ? static_cast<float>(Scrollbar::pixelsPerLineStep(priv->viewSize.height())) : 0;

    if (!isEnd && shouldInvertDirectionForScrollEvent(priv->mouseIsOverScrollbar, gdk_event_get_modifier_state(event) & GDK_SHIFT_MASK)) {
        wheelTicks = wheelTicks.transposedSize();
        std::swap(stepX, stepY);
    }

    FloatSize delta;
#if GTK_CHECK_VERSION(4, 7, 0)
    // Keep in sync with https://gitlab.gnome.org/GNOME/gtk/-/blob/493660a296af3b8a140714988ddece4199818a04/gtk/gtkscrolledwindow.c#L204
    static const double gtkScrollDeltaMultiplier = 2.5;
    if (hasPreciseScrollingDeltas)
        delta = wheelTicks.scaled(gtkScrollDeltaMultiplier);
    else
        delta = wheelTicks.scaled(stepX, stepY);
#else
    delta = wheelTicks.scaled(stepX, stepY);
#endif

    priv->pageProxy->handleNativeWheelEvent(NativeWebWheelEvent::create(event, position, position, delta, wheelTicks, phase, WebWheelEvent::Phase::None, hasPreciseScrollingDeltas));

    return GDK_EVENT_STOP;
}

static void webkitWebViewBaseScrollBegin(WebKitWebViewBase* webViewBase, GtkEventController* controller)
{
    handleScroll(webViewBase, 0, 0, false, controller);
}

static gboolean webkitWebViewBaseScroll(WebKitWebViewBase* webViewBase, double deltaX, double deltaY, GtkEventController* eventController)
{
    return handleScroll(webViewBase, deltaX, deltaY, false, eventController);
}

static void webkitWebViewBaseScrollEnd(WebKitWebViewBase* webViewBase, GtkEventController* controller)
{
    handleScroll(webViewBase, 0, 0, true, controller);
}
#endif

// Returns a point just outside the view, to synthesize a mouse event that lets WebCore know the pointer left it.
// It takes the edge of the view closest to the last known pointer position and goes one pixel past it. This is not
// necessarily the closest point outside the view, but it's simple to calculate and surely good enough.
static IntPoint pointOutsideViewClosestTo(const IntPoint& position, const IntSize& viewSize)
{
    int xDistanceFromRightEdge = viewSize.width() - position.x();
    int yDistanceFromBottomEdge = viewSize.height() - position.y();
    if (position.x() <= xDistanceFromRightEdge && position.x() <= position.y() && position.x() <= yDistanceFromBottomEdge)
        return { -1, position.y() };
    if (xDistanceFromRightEdge <= position.x() && xDistanceFromRightEdge <= position.y() && xDistanceFromRightEdge <= yDistanceFromBottomEdge)
        return { viewSize.width(), position.y() };
    if (position.y() <= position.x() && position.y() <= xDistanceFromRightEdge && position.y() <= yDistanceFromBottomEdge)
        return { position.x(), -1 };
    ASSERT(yDistanceFromBottomEdge <= position.x());
    ASSERT(yDistanceFromBottomEdge <= position.y());
    ASSERT(yDistanceFromBottomEdge <= xDistanceFromRightEdge);
    return { position.x(), viewSize.height() };
}

#if !USE(GTK4)
#if ENABLE(CONTEXT_MENUS)
static gboolean webkitWebViewBasePopupMenu(GtkWidget* widget)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    GdkEvent* currentEvent = gtk_get_current_event();
    if (!currentEvent)
        currentEvent = gdk_event_new(GDK_NOTHING);
    priv->contextMenuEvent.reset(currentEvent);
    priv->pageProxy->handleContextMenuKeyEvent();

    return TRUE;
}
#endif // ENABLE(CONTEXT_MENUS)

static gboolean webkitWebViewBaseMotionNotifyEvent(GtkWidget* widget, GdkEventMotion* event)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    if (priv->dialog) {
        auto* widgetClass = GTK_WIDGET_CLASS(webkit_web_view_base_parent_class);
        return widgetClass->motion_notify_event ? widgetClass->motion_notify_event(widget, event) : GDK_EVENT_PROPAGATE;
    }

    if (gdk_device_get_source(gdk_event_get_source_device(reinterpret_cast<GdkEvent*>(event))) == GDK_SOURCE_TOUCHSCREEN)
        return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->motion_notify_event(widget, event);

    if (priv->pointerLockManager) {
        double x, y;
        gdk_event_get_root_coords(reinterpret_cast<GdkEvent*>(event), &x, &y);
        priv->pointerLockManager->didReceiveMotionEvent(FloatPoint(x, y));
        return GDK_EVENT_STOP;
    }

    webkitWebViewBaseHandleMouseEvent(webViewBase, reinterpret_cast<GdkEvent*>(event));

    return GDK_EVENT_PROPAGATE;
}

static gboolean webkitWebViewBaseCrossingNotifyEvent(GtkWidget* widget, GdkEventCrossing* crossingEvent)
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    if (priv->dialog)
        return GDK_EVENT_PROPAGATE;

#if ENABLE(DEVELOPER_MODE)
    // Do not send mouse move events to the WebProcess for crossing events during testing.
    // WTR never generates crossing events and they can confuse tests.
    // https://bugs.webkit.org/show_bug.cgi?id=185072.
    if (priv->pageProxy->configuration().processPool().configuration().fullySynchronousModeIsAllowedForTesting()) [[unlikely]]
        return GDK_EVENT_PROPAGATE;
#endif

    // In the case of crossing events, it's very important the actual coordinates the WebProcess receives, because once the mouse leaves
    // the web view, the WebProcess won't receive more events until the mouse enters again in the web view. So, if the coordinates of the leave
    // event are not accurate, the WebProcess might not know the mouse left the view. This can happen because of double to integer conversion,
    // if the coordinates of the leave event are for example (25.2, -0.9), the WebProcess will receive (25, 0) and any hit test will succeed
    // because those coordinates are inside the web view.
    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    double xEvent, yEvent;
    gdk_event_get_coords(reinterpret_cast<GdkEvent*>(crossingEvent), &xEvent, &yEvent);
    double width = allocation.width;
    double height = allocation.height;
    double x = xEvent;
    double y = yEvent;
    if (x < 0 && x > -1)
        x = -1;
    else if (x >= width && x < width + 1)
        x = width + 1;
    if (y < 0 && y > -1)
        y = -1;
    else if (y >= height && y < height + 1)
        y = height + 1;

    // On Wayland, leave events carry no position: GDK fills them with the last known pointer position, which is still
    // inside the view when the pointer leaves quickly, so WebCore would keep hovering the element under it. Use a point
    // just outside the edge closest to that position instead, like webkitWebViewBaseLeave() does for GTK4.
    if (crossingEvent->type == GDK_LEAVE_NOTIFY && crossingEvent->mode == GDK_CROSSING_NORMAL && crossingEvent->detail != GDK_NOTIFY_INFERIOR
        && x >= 0 && x < width && y >= 0 && y < height) {
        auto pointOutside = pointOutsideViewClosestTo(roundedIntPoint(DoublePoint(x, y)), IntSize(allocation.width, allocation.height));
        x = pointOutside.x();
        y = pointOutside.y();
    }

    GdkEvent* event = reinterpret_cast<GdkEvent*>(crossingEvent);
    GUniquePtr<GdkEvent> copiedEvent;
    if (x != xEvent || y != yEvent) {
        copiedEvent.reset(gdk_event_copy(event));
        copiedEvent->crossing.x = x;
        copiedEvent->crossing.y = y;
    }

    webkitWebViewBaseHandleMouseEvent(webViewBase, copiedEvent ? copiedEvent.get() : event);

    return GDK_EVENT_PROPAGATE;
}
#endif

#if USE(GTK4)
static void webkitWebViewBaseEnter(WebKitWebViewBase* webViewBase, double x, double y, GtkEventController*)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

#if ENABLE(DEVELOPER_MODE)
    // Do not send mouse move events to the WebProcess for crossing events during testing.
    // WTR never generates crossing events and they can confuse tests.
    // https://bugs.webkit.org/show_bug.cgi?id=185072.
    if (priv->pageProxy->configuration().processPool().configuration().fullySynchronousModeIsAllowedForTesting()) [[unlikely]]
        return;
#endif

    priv->pageProxy->handleMouseEvent(NativeWebMouseEvent::create(DoublePoint(x, y)));
}

static gboolean webkitWebViewBaseMotion(WebKitWebViewBase* webViewBase, double x, double y, GtkEventController* controller)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return GDK_EVENT_PROPAGATE;

    if (priv->pointerLockManager) {
        priv->pointerLockManager->didReceiveMotionEvent(FloatPoint(x, y));
        return GDK_EVENT_STOP;
    }

    auto* event = gtk_event_controller_get_current_event(controller);
    std::optional<FloatSize> movementDelta;
    MotionEvent motionEvent(FloatPoint(x, y), FloatPoint(x, y), gdk_event_get_modifier_state(event));
    if (priv->lastMotionEvent)
        movementDelta = motionEvent.position - priv->lastMotionEvent->position;
    priv->lastMotionEvent = WTF::move(motionEvent);

    webViewBase->priv->pageProxy->handleMouseEvent(NativeWebMouseEvent::create(event, DoublePoint(x, y), 0, movementDelta));

    return GDK_EVENT_PROPAGATE;
}

static void webkitWebViewBaseLeave(WebKitWebViewBase* webViewBase, GtkEventController*)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

#if ENABLE(DEVELOPER_MODE)
    // Do not send mouse move events to the WebProcess for crossing events during testing.
    // WTR never generates crossing events and they can confuse tests.
    // https://bugs.webkit.org/show_bug.cgi?id=185072.
    if (priv->pageProxy->configuration().processPool().configuration().fullySynchronousModeIsAllowedForTesting()) [[unlikely]]
        return;
#endif

    if (!priv->lastMotionEvent)
        return;

    IntSize viewSize(gtk_widget_get_width(GTK_WIDGET(webViewBase)), gtk_widget_get_height(GTK_WIDGET(webViewBase)));
    auto pointOutside = pointOutsideViewClosestTo(roundedIntPoint(priv->lastMotionEvent->position), viewSize);
    priv->pageProxy->handleMouseEvent(NativeWebMouseEvent::create(DoublePoint(pointOutside)));
}
#endif

#if ENABLE(TOUCH_EVENTS)
static void appendTouchEvent(GtkWidget* webViewBase, Vector<WebPlatformTouchPoint>& touchPoints, GdkEvent* event, WebPlatformTouchPoint::State state)
{
    gdouble x, y;
    gdk_event_get_coords(event, &x, &y);
#if USE(GTK4)
    // Events in GTK4 are given in native surface coordinates, which include the surface
    // transform: the offset of the native widget within the surface that leaves room for
    // the client-side decoration shadows. That offset is outside the widget hierarchy, so
    // gtk_widget_translate_coordinates() doesn't account for it and it has to be removed
    // first, just like GTK's own translate_event_coordinates() does.
    auto* native = gtk_widget_get_native(webViewBase);
    double surfaceTransformX = 0, surfaceTransformY = 0;
    gtk_native_get_surface_transform(native, &surfaceTransformX, &surfaceTransformY);
    x -= surfaceTransformX;
    y -= surfaceTransformY;
    gtk_widget_translate_coordinates(GTK_WIDGET(native), webViewBase, x, y, &x, &y);
#endif

    gdouble xRoot, yRoot;
    gdk_event_get_root_coords(event, &xRoot, &yRoot);

    uint32_t identifier = GPOINTER_TO_UINT(gdk_event_get_event_sequence(event));
    touchPoints.append(WebPlatformTouchPoint(identifier, state, DoublePoint(xRoot, yRoot), DoublePoint(x, y)));
}

static inline WebPlatformTouchPoint::State touchPointStateForEvents(GdkEvent* current, GdkEvent* event)
{
    if (gdk_event_get_event_sequence(current) != gdk_event_get_event_sequence(event))
        return WebPlatformTouchPoint::State::Stationary;

    switch (gdk_event_get_event_type(event)) {
    case GDK_TOUCH_UPDATE:
        return WebPlatformTouchPoint::State::Moved;
    case GDK_TOUCH_BEGIN:
        return WebPlatformTouchPoint::State::Pressed;
    case GDK_TOUCH_END:
        return WebPlatformTouchPoint::State::Released;
    case GDK_TOUCH_CANCEL:
        return WebPlatformTouchPoint::State::Cancelled;
    default:
        return WebPlatformTouchPoint::State::Stationary;
    }
}

static void webkitWebViewBaseGetTouchPointsForEvent(WebKitWebViewBase* webViewBase, GdkEvent* event, Vector<WebPlatformTouchPoint>& touchPoints)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    GdkEventType type = gdk_event_get_event_type(event);
    bool touchEnd = (type == GDK_TOUCH_END) || (type == GDK_TOUCH_CANCEL);
    touchPoints.reserveInitialCapacity(touchEnd ? priv->touchEvents.size() + 1 : priv->touchEvents.size());

    GtkWidget* widget = GTK_WIDGET(webViewBase);
    for (const auto& it : priv->touchEvents)
        appendTouchEvent(widget, touchPoints, it.value.get(), touchPointStateForEvents(it.value.get(), event));

    // Touch was already removed from the TouchEventsMap, add it here.
    if (touchEnd) {
        auto state = type == GDK_TOUCH_CANCEL ? WebPlatformTouchPoint::State::Cancelled : WebPlatformTouchPoint::State::Released;
        appendTouchEvent(widget, touchPoints, event, state);
    }
}

static void webkitWebViewBaseCancelTouchSequences(WebKitWebViewBase* webViewBase)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->touchEvents.isEmpty())
        return;

    Vector<WebPlatformTouchPoint> touchPoints(ReserveCapacityTag { }, priv->touchEvents.size());
    GtkWidget* widget = GTK_WIDGET(webViewBase);
    for (const auto& it : priv->touchEvents)
        appendTouchEvent(widget, touchPoints, it.value.get(), WebPlatformTouchPoint::State::Cancelled);

    priv->touchEvents.clear();
    priv->touchClaimSequence = nullptr;

    // The page may not have answered the touch events of the sequence yet. End its gesture now, and don't detect
    // gestures from the answers that are still to come, if the touch cancel is queued for the page: it isn't
    // without a web process or a main frame, and then no answer comes.
    webkitWebViewBaseCancelTouchGesture(webViewBase, nullptr);
    priv->pageProxy->handleTouchEvent(nullptr, NativeWebTouchEvent::create(WebEventType::TouchCancel, { }, WTF::move(touchPoints)));
    priv->isWaitingForTouchCancel = priv->pageProxy->isProcessingTouchEvents();
}

#if USE(GTK4)
static gboolean webkitWebViewBaseTouchEvent(GtkWidget* widget, GdkEvent* event)
#else
static gboolean webkitWebViewBaseTouchEvent(GtkWidget* widget, GdkEventTouch* event)
#endif
{
    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    if (priv->dialog)
        return GDK_EVENT_STOP;

    // The events go on to the other event controllers, those of the application and of the ancestors included.
    // GTK 3 runs the event controllers of the web view itself, touchClaimGesture included, in the default handler.
    auto propagate = [&] {
#if USE(GTK4)
        return GDK_EVENT_PROPAGATE;
#else
        return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->touch_event(widget, event);
#endif
    };

    GdkEvent* touchEvent = reinterpret_cast<GdkEvent*>(event);
    uint32_t sequence = GPOINTER_TO_UINT(gdk_event_get_event_sequence(touchEvent));

    GdkEventType type = gdk_event_get_event_type(touchEvent);

    if (!priv->touchSequencesOwnedByAncestor.isEmpty()) {
        switch (type) {
        case GDK_TOUCH_BEGIN:
            priv->touchSequencesOwnedByAncestor.add(sequence);
            return propagate();
        case GDK_TOUCH_END:
        case GDK_TOUCH_CANCEL:
            if (priv->touchSequencesOwnedByAncestor.remove(sequence))
                return propagate();
            break;
        default:
            if (priv->touchSequencesOwnedByAncestor.contains(sequence))
                return propagate();
            break;
        }
    }

    bool startsTouchSequence = false;
    switch (type) {
    case GDK_TOUCH_BEGIN: {
        gtk_widget_grab_focus(widget);
        startsTouchSequence = priv->touchEvents.isEmpty();
        if (startsTouchSequence)
            priv->touchClaimSequence = gdk_event_get_event_sequence(touchEvent);
        ASSERT(!priv->touchEvents.contains(sequence));
#if USE(GTK4)
        GRefPtr<GdkEvent> event = touchEvent;
#else
        GUniquePtr<GdkEvent> event(gdk_event_copy(touchEvent));
#endif
        priv->touchEvents.add(sequence, WTF::move(event));
        break;
    }
    case GDK_TOUCH_UPDATE: {
        auto it = priv->touchEvents.find(sequence);
        if (it == priv->touchEvents.end())
            return propagate();
#if USE(GTK4)
        it->value = touchEvent;
#else
        it->value.reset(gdk_event_copy(touchEvent));
#endif
        break;
    }
    case GDK_TOUCH_CANCEL:
        [[fallthrough]];
    case GDK_TOUCH_END:
        if (!priv->touchEvents.contains(sequence))
            return propagate();
        priv->touchEvents.remove(sequence);
        if (gdk_event_get_event_sequence(touchEvent) == priv->touchClaimSequence)
            priv->touchClaimSequence = nullptr;
        break;
    default:
#if !USE(GTK4)
        ASSERT_NOT_REACHED();
#endif
        return propagate();
    }

    Vector<WebPlatformTouchPoint> touchPoints;
    webkitWebViewBaseGetTouchPointsForEvent(webViewBase, touchEvent, touchPoints);

    // A touch stops kinetic scrolling, as fingers touching a touchpad do. Only the first finger, so that another one
    // doesn't interrupt a drag. This doesn't wait for the page: the page can't cancel it.
    if (startsTouchSequence) {
        auto position = touchPoints.last().position();
        webkitWebViewBaseSynthesizeWheelEvent(webViewBase, touchEvent, 0, 0, position.x(), position.y(), WheelEventPhase::MayBegin, WheelEventPhase::NoPhase, true);
    }

    priv->pageProxy->handleTouchEvent(nullptr, NativeWebTouchEvent::create(touchEvent, WTF::move(touchPoints)));

    return propagate();
}

static void webkitWebViewBaseTouchClaimGestureUpdate(WebKitWebViewBase* webViewBase, double offsetX, double offsetY, GtkGesture* gesture)
{
    auto* sequence = gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(gesture));
    if (gtk_gesture_get_sequence_state(gesture, sequence) == GTK_EVENT_SEQUENCE_CLAIMED)
        return;

    if (gtk_drag_check_threshold(GTK_WIDGET(webViewBase), 0, 0, static_cast<int>(offsetX), static_cast<int>(offsetY)))
        gtk_gesture_set_state(gesture, GTK_EVENT_SEQUENCE_CLAIMED);
}

// A gesture of an ancestor in the capture phase claimed the first finger, or GTK cancelled it, for example when a grab
// broke: the touches are cancelled for the page. The events of the finger don't reach the web view any more.
static void webkitWebViewBaseTouchClaimGestureCancel(WebKitWebViewBase* webViewBase, GdkEventSequence* sequence, GtkGesture*)
{
    if (sequence == webViewBase->priv->touchClaimSequence)
        webkitWebViewBaseCancelTouchSequences(webViewBase);
}

// A gesture of an ancestor in the bubble phase claimed the first finger: the touches are cancelled for the page, and
// the fingers are left to the ancestor until they are lifted.
static void webkitWebViewBaseTouchClaimGestureSequenceStateChanged(WebKitWebViewBase* webViewBase, GdkEventSequence* sequence, GtkEventSequenceState state, GtkGesture*)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (state != GTK_EVENT_SEQUENCE_DENIED || sequence != priv->touchClaimSequence)
        return;

    for (auto touchSequence : priv->touchEvents.keys())
        priv->touchSequencesOwnedByAncestor.add(touchSequence);
    webkitWebViewBaseCancelTouchSequences(webViewBase);
}

// Forgets the touch sequences whose ends the web view won't get, once their touches have been cancelled for the page.
static void webkitWebViewBaseResetTouchClaimGesture(WebKitWebViewBase* webViewBase)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    ASSERT(priv->touchEvents.isEmpty());
    gtk_event_controller_reset(GTK_EVENT_CONTROLLER(priv->touchClaimGesture));
    priv->touchSequencesOwnedByAncestor.clear();
}
#endif // ENABLE(TOUCH_EVENTS)

void webkitWebViewBaseSetEnableBackForwardNavigationGesture(WebKitWebViewBase* webViewBase, bool enabled)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->isBackForwardNavigationGestureEnabled = enabled;

    if (auto* controller = webkitWebViewBaseViewGestureController(webViewBase))
        controller->setSwipeGestureEnabled(enabled);

    priv->pageProxy->setShouldRecordNavigationSnapshots(enabled);
}

ViewGestureController* webkitWebViewBaseViewGestureController(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->viewGestureController.get();
}

bool webkitWebViewBaseBeginBackSwipeForTesting(WebKitWebViewBase* webViewBase)
{
    if (auto* gestureController = webkitWebViewBaseViewGestureController(webViewBase))
        return gestureController->beginSimulatedSwipeInDirectionForTesting(ViewGestureController::SwipeDirection::Back);

    return FALSE;
}

bool webkitWebViewBaseCompleteBackSwipeForTesting(WebKitWebViewBase* webViewBase)
{
    if (auto* gestureController = webkitWebViewBaseViewGestureController(webViewBase))
        return gestureController->completeSimulatedSwipeInDirectionForTesting(ViewGestureController::SwipeDirection::Back);

    return FALSE;
}

GVariant* webkitWebViewBaseContentsOfUserInterfaceItem(WebKitWebViewBase* webViewBase, const char* userInterfaceItem)
{
    if (g_strcmp0(userInterfaceItem, "validationBubble"))
        return nullptr;

    WebPageProxy* page = webViewBase->priv->pageProxy.get();
    auto* validationBubble = page->validationBubble();
    String message = validationBubble ? validationBubble->message() : emptyString();
    double fontSize = validationBubble ? validationBubble->fontSize() : 0;

    GVariantBuilder subBuilder;
    g_variant_builder_init(&subBuilder, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&subBuilder, "{sv}", "message", gVariantNewString(makeUTF8CString(message)));
    g_variant_builder_add(&subBuilder, "{sv}", "fontSize", g_variant_new_double(fontSize));

    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&builder, "{sv}", userInterfaceItem, g_variant_builder_end(&subBuilder));

    return g_variant_builder_end(&builder);
}

static gboolean webkitWebViewBaseQueryTooltip(GtkWidget* widget, gint /* x */, gint /* y */, gboolean keyboardMode, GtkTooltip* tooltip)
{
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;

    if (keyboardMode) {
        // TODO: https://bugs.webkit.org/show_bug.cgi?id=61732.
        notImplemented();
        return FALSE;
    }

    if (priv->tooltipText.length() <= 0)
        return FALSE;

    if (!priv->tooltipArea.isEmpty()) {
        GdkRectangle area = priv->tooltipArea;
        gtk_tooltip_set_tip_area(tooltip, &area);
    } else
        gtk_tooltip_set_tip_area(tooltip, 0);
    gtk_tooltip_set_text(tooltip, priv->tooltipText.legacyCStringPointer());

    return TRUE;
}

#if !USE(GTK4)
static AtkObject* webkitWebViewBaseGetAccessible(GtkWidget* widget)
{
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;
    if (!priv->accessible) {
        // Create the accessible object and associate it to the widget.
        priv->accessible = adoptGRef(ATK_OBJECT(webkitWebViewAccessibleNew(widget)));

        // Set the parent to not break bottom-up navigation.
        if (auto* parentWidget = gtk_widget_get_parent(widget)) {
            if (auto* axParent = gtk_widget_get_accessible(parentWidget))
                atk_object_set_parent(priv->accessible.get(), axParent);
        }
    }

    return priv->accessible.get();
}
#endif

#if USE(GTK4)
static void webkitWebViewBaseRoot(GtkWidget* widget)
{
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->root(widget);

    webkitWebViewBaseSetToplevelOnScreenWindow(WEBKIT_WEB_VIEW_BASE(widget), ToplevelWindow::forGtkWindow(GTK_WINDOW(gtk_widget_get_root(widget))));
}

static void webkitWebViewBaseUnroot(GtkWidget* widget)
{
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->unroot(widget);

    webkitWebViewBaseSetToplevelOnScreenWindow(WEBKIT_WEB_VIEW_BASE(widget), nullptr);
}
#else
static void webkitWebViewBaseHierarchyChanged(GtkWidget* widget, GtkWidget* oldToplevel)
{
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;
    if (widgetIsOnscreenToplevelWindow(oldToplevel) && priv->toplevelOnScreenWindow && GTK_WINDOW(oldToplevel) == priv->toplevelOnScreenWindow->window()) {
        webkitWebViewBaseSetToplevelOnScreenWindow(WEBKIT_WEB_VIEW_BASE(widget), nullptr);
        return;
    }

    if (!oldToplevel) {
        GtkWidget* toplevel = gtk_widget_get_toplevel(widget);
        if (widgetIsOnscreenToplevelWindow(toplevel))
            webkitWebViewBaseSetToplevelOnScreenWindow(WEBKIT_WEB_VIEW_BASE(widget), ToplevelWindow::forGtkWindow(GTK_WINDOW(toplevel)));
    }
}
#endif

#if USE(GTK4)
static gboolean webkitWebViewBaseGrabFocus(GtkWidget* widget)
{
    gtk_root_set_focus(gtk_widget_get_root(widget), widget);
    return TRUE;
}
#endif

#if USE(GTK4)
static void webkitWebViewBaseMoveFocus(GtkWidget* widget, GtkDirectionType direction)
{
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;
    if (priv->dialog)
        g_signal_emit_by_name(priv->dialog, "move-focus", direction);

    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->move_focus(widget, direction);
}
#else
static gboolean webkitWebViewBaseFocus(GtkWidget* widget, GtkDirectionType direction)
{
    // If a dialog is active, we need to forward focus events there. This
    // ensures that you can tab between elements in the box.
    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(widget)->priv;
    if (priv->dialog) {
        gboolean returnValue;
        g_signal_emit_by_name(priv->dialog, "focus", direction, &returnValue);
        return returnValue;
    }

    return GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->focus(widget, direction);
}
#endif

#if USE(GTK4)
static void webkitWebViewBaseCssChanged(GtkWidget* widget, GtkCssStyleChange* change)
{
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->css_changed(widget, change);

    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->pageProxy->accentColorDidChange();
}
#else
static void webkitWebViewBaseStyleUpdated(GtkWidget* widget)
{
    GTK_WIDGET_CLASS(webkit_web_view_base_parent_class)->style_updated(widget);

    WebKitWebViewBase* webViewBase = WEBKIT_WEB_VIEW_BASE(widget);
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->pageProxy->accentColorDidChange();
}
#endif

static void webkitWebViewBaseZoomBegin(WebKitWebViewBase* webViewBase, GdkEventSequence* sequence, GtkGesture* gesture)
{
    auto* event = gtk_gesture_get_last_event(gesture, sequence);

    // The touch events reach this gesture too, since they go on to the other event controllers.
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->touchpadZoomGestureIgnored = !event || gdk_event_get_event_type(event) != GDK_TOUCHPAD_PINCH;
    if (priv->touchpadZoomGestureIgnored) {
        gtk_gesture_set_state(gesture, GTK_EVENT_SEQUENCE_DENIED);
        return;
    }

    double x, y;
    gtk_gesture_get_bounding_box_center(gesture, &x, &y);

    webkitWebViewBaseSynthesizeWheelEvent(webViewBase, event, 0, 0, x, y, WheelEventPhase::Began, WheelEventPhase::NoPhase, true);
}

static void webkitWebViewBaseZoomChanged(WebKitWebViewBase* webViewBase, gdouble scale, GtkGesture* gesture)
{
    if (webViewBase->priv->touchpadZoomGestureIgnored)
        return;

    gtk_gesture_set_state(gesture, GTK_EVENT_SEQUENCE_CLAIMED);

    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase);
    if (!controller)
        return;

    double x, y;
    gtk_gesture_get_bounding_box_center(gesture, &x, &y);
    FloatPoint origin = FloatPoint(x, y);

    controller->setMagnification(scale, origin);
}

static void webkitWebViewBaseZoomEnd(WebKitWebViewBase* webViewBase, GdkEventSequence* sequence, GtkGesture* gesture)
{
    if (std::exchange(webViewBase->priv->touchpadZoomGestureIgnored, false))
        return;

    gtk_gesture_set_state(gesture, GTK_EVENT_SEQUENCE_CLAIMED);

    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase);
    if (!controller)
        return;

    controller->endMagnification();
}

static void webkitWebViewBaseSynthesizeTap(WebKitWebViewBase* webViewBase, unsigned button, unsigned buttons, double x, double y, unsigned modifiers, int clickCount)
{
    webkitWebViewBaseSynthesizeMouseEvent(webViewBase, MouseEventType::Motion, 0, 0, x, y, modifiers, clickCount, mousePointerEventType(), PlatformMouseEvent::IsTouch::Yes, SyntheticClickType::OneFingerTap);
    webkitWebViewBaseSynthesizeMouseEvent(webViewBase, MouseEventType::Press, button, buttons, x, y, modifiers, clickCount, mousePointerEventType(), PlatformMouseEvent::IsTouch::Yes, SyntheticClickType::OneFingerTap);
    webkitWebViewBaseSynthesizeMouseEvent(webViewBase, MouseEventType::Release, button, 0, x, y, modifiers, clickCount, mousePointerEventType(), PlatformMouseEvent::IsTouch::Yes, SyntheticClickType::OneFingerTap);
}

#if ENABLE(TOUCH_EVENTS)
static uint32_t touchEventTime(const GdkEvent* event)
{
    return event ? gdk_event_get_time(const_cast<GdkEvent*>(event)) : GDK_CURRENT_TIME;
}

// The touch actions where the touches of the current sequence went down. The gestures are detected once the page
// has answered the touch events, so they are known by then.
static OptionSet<TouchAction> webkitWebViewBaseTouchActions(WebKitWebViewBase* webViewBase)
{
#if ENABLE(COORDINATED_TOUCH_EVENTS)
    return webViewBase->priv->pageProxy->touchActionsForCurrentTouches();
#else
    UNUSED_PARAM(webViewBase);
    return TouchAction::Auto;
#endif
}

// Whether the scroll event of a drag should be sent, after zeroing its deltas in the directions that touch-action
// doesn't allow.
static bool webkitWebViewBaseFilterTouchPan(WebKitWebViewBase* webViewBase, TouchActionPanFilter::Phase phase, FloatSize& delta)
{
    double deltaX = delta.width();
    double deltaY = delta.height();
    if (!webViewBase->priv->touchActionPanFilter.filter(webkitWebViewBaseTouchActions(webViewBase), phase, deltaX, deltaY))
        return false;
    delta = FloatSize(deltaX, deltaY);
    return true;
}

static void webkitWebViewBaseBeginTouchDrag(WebKitWebViewBase* webViewBase, const GdkEvent* event, FloatPoint startPosition, FloatSize delta, bool emulatesMouse)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->touchDrag = WebKitWebViewBasePrivate::TouchDrag { startPosition, startPosition, emulatesMouse };

    if (emulatesMouse) {
        // Drag after long press forwards emulated mouse events (for e.g. text selection)
        webkitWebViewBaseSynthesizeMouseEvent(webViewBase, MouseEventType::Motion, 0, 0, startPosition.x(), startPosition.y(), priv->touchModifiers, 1, mousePointerEventType(), PlatformMouseEvent::IsTouch::Yes);
        webkitWebViewBaseSynthesizeMouseEvent(webViewBase, MouseEventType::Press, GDK_BUTTON_PRIMARY, GDK_BUTTON1_MASK, startPosition.x(), startPosition.y(), priv->touchModifiers, 1, mousePointerEventType(), PlatformMouseEvent::IsTouch::Yes);
        return;
    }

    // The direction of the first movement decides whether the drag scrolls at all.
    if (!webkitWebViewBaseFilterTouchPan(webViewBase, TouchActionPanFilter::Phase::Begin, delta))
        return;
    priv->touchDrag->isPanning = true;

    // As in WPE, the scroll begins with the first movement, so that the scrolling code latches on the element
    // that can scroll in its direction.
    webkitWebViewBaseSynthesizeWheelEvent(webViewBase, event, delta.width(), delta.height(), startPosition.x(), startPosition.y(), WheelEventPhase::Began, WheelEventPhase::NoPhase, true);
}

static void webkitWebViewBaseUpdateTouchDrag(WebKitWebViewBase* webViewBase, const GdkEvent* event, FloatPoint position, FloatSize delta)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    auto& drag = *priv->touchDrag;
    drag.position = position;

    if (drag.emulatesMouse) {
        webkitWebViewBaseSynthesizeMouseEvent(webViewBase, MouseEventType::Motion, GDK_BUTTON_PRIMARY, GDK_BUTTON1_MASK, position.x(), position.y(), priv->touchModifiers, 0, mousePointerEventType(), PlatformMouseEvent::IsTouch::Yes);
        return;
    }

    if (!webkitWebViewBaseFilterTouchPan(webViewBase, TouchActionPanFilter::Phase::Update, delta) || delta.isZero())
        return;

    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase);
    if (controller && controller->isSwipeGestureEnabled()) {
        FloatSize swipeDelta(-delta.width() / Scrollbar::pixelsPerLineStep(), -delta.height() / Scrollbar::pixelsPerLineStep());
        PlatformGtkScrollData scrollData = { .delta = swipeDelta, .eventTime = static_cast<int32_t>(touchEventTime(event)), .source = GDK_SOURCE_TOUCHSCREEN, .isEnd = false };
        if (controller->handleScrollWheelEvent(&scrollData))
            return;
    }

    webkitWebViewBaseSynthesizeWheelEvent(webViewBase, event, delta.width(), delta.height(), drag.startPosition.x(), drag.startPosition.y(), WheelEventPhase::Changed, WheelEventPhase::NoPhase, true);
}

enum class TouchGestureEnd : bool { Ended, Cancelled };

static void webkitWebViewBaseEndTouchDrag(WebKitWebViewBase* webViewBase, const GdkEvent* event, TouchGestureEnd end)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    auto drag = *std::exchange(priv->touchDrag, std::nullopt);

    if (drag.emulatesMouse) {
        webkitWebViewBaseSynthesizeMouseEvent(webViewBase, MouseEventType::Release, GDK_BUTTON_PRIMARY, 0, drag.position.x(), drag.position.y(), priv->touchModifiers, 0, mousePointerEventType(), PlatformMouseEvent::IsTouch::Yes);
        return;
    }

    // A drag that touch-action kept from scrolling has nothing to end.
    FloatSize delta;
    if (!webkitWebViewBaseFilterTouchPan(webViewBase, TouchActionPanFilter::Phase::End, delta))
        return;

    if (ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase)) {
        if (end == TouchGestureEnd::Cancelled)
            controller->cancelSwipe();
        else if (controller->isSwipeGestureEnabled()) {
            PlatformGtkScrollData scrollData = { .delta = FloatSize(), .eventTime = static_cast<int32_t>(touchEventTime(event)), .source = GDK_SOURCE_TOUCHSCREEN, .isEnd = true };
            if (controller->handleScrollWheelEvent(&scrollData))
                return;
        }
    }

    // Ending the scroll lets the scrolling code start kinetic scrolling from the deltas of the drag.
    auto phase = end == TouchGestureEnd::Ended ? WheelEventPhase::Ended : WheelEventPhase::Cancelled;
    webkitWebViewBaseSynthesizeWheelEvent(webViewBase, event, 0, 0, drag.startPosition.x(), drag.startPosition.y(), phase, WheelEventPhase::NoPhase, true);
}

static void webkitWebViewBaseEndTouchZoom(WebKitWebViewBase* webViewBase)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (!std::exchange(priv->isTouchZooming, false))
        return;

    if (!std::exchange(priv->touchZoomChanged, false))
        return;

    if (ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase))
        controller->endMagnification();
}

static bool webkitWebViewBaseIsLongPress(WebKitWebViewBase* webViewBase, MonotonicTime time)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    return time - priv->touchDownTime >= priv->touchSettings.longPressTime;
}

static void webkitWebViewBaseCompleteTap(WebKitWebViewBase* webViewBase, FloatPoint position, MonotonicTime time)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    // A long press shows the context menu when the finger is lifted.
    if (webkitWebViewBaseIsLongPress(webViewBase, time)) {
        priv->lastTap = std::nullopt;
        webkitWebViewBaseSynthesizeTap(webViewBase, GDK_BUTTON_SECONDARY, GDK_BUTTON3_MASK, position.x(), position.y(), priv->touchModifiers, 1);
        return;
    }

    // Count the taps that follow each other closely, as GtkGestureClick counts presses: a tap counts when its finger
    // touches down within gtk-double-click-time of the previous one. GtkGestureClick only checks
    // gtk-double-click-distance for mice, so neither does this.
    int clickCount = 1;
    if (priv->lastTap && priv->touchDownTime - priv->lastTap->touchDownTime <= priv->touchSettings.doubleClickTime)
        clickCount = priv->lastTap->clickCount + 1;
    priv->lastTap = WebKitWebViewBasePrivate::LastTap { priv->touchDownTime, clickCount };

    webkitWebViewBaseSynthesizeTap(webViewBase, GDK_BUTTON_PRIMARY, GDK_BUTTON1_MASK, position.x(), position.y(), priv->touchModifiers, clickCount);
}

static void webkitWebViewBaseCancelTouchGesture(WebKitWebViewBase* webViewBase, const GdkEvent* event)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->touchGestureDetector.reset();
    // A touch sequence that the page cancelled between two taps keeps them from counting as a double tap.
    priv->lastTap = std::nullopt;
    if (priv->touchDrag)
        webkitWebViewBaseEndTouchDrag(webViewBase, event, TouchGestureEnd::Cancelled);
    webkitWebViewBaseEndTouchZoom(webViewBase);
}

void webkitWebViewBaseDoneWithTouchEvent(WebKitWebViewBase* webViewBase, const WebTouchEvent& event, const GdkEvent* nativeEvent, bool wasEventHandled)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    auto& detector = priv->touchGestureDetector;

    if (priv->isWaitingForTouchCancel) {
        if (event.type() == WebEventType::TouchCancel)
            priv->isWaitingForTouchCancel = false;
        return;
    }

    if (event.type() == WebEventType::TouchStart && !detector.isActive()) {
        int dragThreshold, longPressTime, doubleClickTime;
        g_object_get(gtk_widget_get_settings(GTK_WIDGET(webViewBase)), "gtk-dnd-drag-threshold", &dragThreshold, "gtk-long-press-time", &longPressTime, "gtk-double-click-time", &doubleClickTime, nullptr);
        priv->touchSettings = {
            .dragThreshold = static_cast<double>(dragThreshold),
            .longPressTime = Seconds::fromMilliseconds(longPressTime),
            .doubleClickTime = Seconds::fromMilliseconds(doubleClickTime),
        };
    }
    double dragThreshold = priv->touchSettings.dragThreshold;

    if (wasEventHandled) {
        // A cancelled touch move stops scrolling and the other gestures, but not a tap while the finger is still
        // within the drag threshold: a finger always moves a little during a tap. Let the detector see the move,
        // without acting on it, so that it notices when the finger goes farther.
        if (event.type() == WebEventType::TouchMove && event.touchPoints().size() == 1
            && detector.isActive() && detector.gesture() == TouchGestureDetector::Gesture::Tap) {
            detector.handleEvent(event, dragThreshold);
            if (detector.gesture() == TouchGestureDetector::Gesture::Tap)
                return;
        }

        webkitWebViewBaseCancelTouchGesture(webViewBase, nativeEvent);
        return;
    }

    detector.handleEvent(event, dragThreshold);
    auto gesture = detector.gesture();
    auto phase = detector.phase();

    // A drag that turned into a zoom, or a gesture that was given up.
    if (priv->touchDrag && gesture != TouchGestureDetector::Gesture::Drag)
        webkitWebViewBaseEndTouchDrag(webViewBase, nativeEvent, TouchGestureEnd::Cancelled);
    if (priv->isTouchZooming && gesture != TouchGestureDetector::Gesture::Zoom)
        webkitWebViewBaseEndTouchZoom(webViewBase);

    switch (gesture) {
    case TouchGestureDetector::Gesture::None:
        break;
    case TouchGestureDetector::Gesture::Tap:
        switch (phase) {
        case TouchGestureDetector::Phase::Began:
            priv->touchDownTime = event.timestamp();
            priv->touchModifiers = toPlatformModifiers(event.modifiers());
            break;
        case TouchGestureDetector::Phase::Ended:
            webkitWebViewBaseCompleteTap(webViewBase, detector.position(), event.timestamp());
            break;
        case TouchGestureDetector::Phase::Cancelled:
        case TouchGestureDetector::Phase::None:
        case TouchGestureDetector::Phase::Changed:
            break;
        }
        break;
    case TouchGestureDetector::Gesture::Drag:
        switch (phase) {
        case TouchGestureDetector::Phase::Began:
            // A drag or a zoom between two taps keeps them from counting as a double tap.
            priv->lastTap = std::nullopt;
            webkitWebViewBaseBeginTouchDrag(webViewBase, nativeEvent, detector.startPosition(), detector.delta(), webkitWebViewBaseIsLongPress(webViewBase, event.timestamp()));
            if (priv->touchDrag->emulatesMouse)
                webkitWebViewBaseUpdateTouchDrag(webViewBase, nativeEvent, detector.position(), detector.delta());
            break;
        case TouchGestureDetector::Phase::Changed:
            if (priv->touchDrag)
                webkitWebViewBaseUpdateTouchDrag(webViewBase, nativeEvent, detector.position(), detector.delta());
            break;
        case TouchGestureDetector::Phase::Ended:
            if (priv->touchDrag) {
                webkitWebViewBaseUpdateTouchDrag(webViewBase, nativeEvent, detector.position(), detector.delta());
                webkitWebViewBaseEndTouchDrag(webViewBase, nativeEvent, TouchGestureEnd::Ended);
            }
            break;
        case TouchGestureDetector::Phase::Cancelled:
            if (priv->touchDrag)
                webkitWebViewBaseEndTouchDrag(webViewBase, nativeEvent, TouchGestureEnd::Cancelled);
            break;
        case TouchGestureDetector::Phase::None:
            break;
        }
        break;
    case TouchGestureDetector::Gesture::Zoom:
        switch (phase) {
        case TouchGestureDetector::Phase::Began:
            priv->lastTap = std::nullopt;
            priv->isTouchZooming = true;
            priv->touchZoomChanged = false;
            break;
        case TouchGestureDetector::Phase::Changed:
            if (priv->isTouchZooming && detector.scale() != 1 && touchActionsAllowPinchZoom(webkitWebViewBaseTouchActions(webViewBase))) {
                priv->touchZoomChanged = true;
                if (ViewGestureController* controller = webkitWebViewBaseViewGestureController(webViewBase))
                    controller->setMagnification(detector.scale(), detector.zoomCenter());
            }
            break;
        case TouchGestureDetector::Phase::Ended:
        case TouchGestureDetector::Phase::Cancelled:
            webkitWebViewBaseEndTouchZoom(webViewBase);
            break;
        case TouchGestureDetector::Phase::None:
            break;
        }
        break;
    }
}

bool webkitWebViewBaseIsTouchPanInProgress(WebKitWebViewBase* webViewBase)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    return (priv->touchDrag && priv->touchDrag->isPanning) || priv->touchZoomChanged;
}
#endif // ENABLE(TOUCH_EVENTS)

static void webkitWebViewBaseConstructed(GObject* object)
{
    G_OBJECT_CLASS(webkit_web_view_base_parent_class)->constructed(object);

    GtkWidget* viewWidget = GTK_WIDGET(object);
    gtk_widget_set_can_focus(viewWidget, TRUE);

    WebKitWebViewBasePrivate* priv = WEBKIT_WEB_VIEW_BASE(object)->priv;
    lazyInitialize(priv->pageClient, makeUniqueWithoutRefCountedCheck<PageClientImpl>(viewWidget));
    gtk_widget_set_parent(priv->keyBindingTranslator.widget(), viewWidget);

#if ENABLE(DRAG_SUPPORT)
    priv->dropTarget = makeUnique<DropTarget>(viewWidget);
#endif

#if USE(GTK4)
    auto* controller = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    g_signal_connect_object(controller, "scroll-begin", G_CALLBACK(webkitWebViewBaseScrollBegin), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(controller, "scroll", G_CALLBACK(webkitWebViewBaseScroll), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(controller, "scroll-end", G_CALLBACK(webkitWebViewBaseScrollEnd), viewWidget, G_CONNECT_SWAPPED);
    gtk_widget_add_controller(viewWidget, controller);

    controller = gtk_event_controller_motion_new();
    g_signal_connect_object(controller, "enter", G_CALLBACK(webkitWebViewBaseEnter), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(controller, "motion", G_CALLBACK(webkitWebViewBaseMotion), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(controller, "leave", G_CALLBACK(webkitWebViewBaseLeave), viewWidget, G_CONNECT_SWAPPED);
    gtk_widget_add_controller(viewWidget, controller);

    controller = gtk_event_controller_focus_new();
    g_signal_connect_object(controller, "enter", G_CALLBACK(webkitWebViewBaseFocusEnter), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(controller, "leave", G_CALLBACK(webkitWebViewBaseFocusLeave), viewWidget, G_CONNECT_SWAPPED);
    gtk_widget_add_controller(viewWidget, controller);

    controller = gtk_event_controller_key_new();
    g_signal_connect_object(controller, "key-pressed", G_CALLBACK(webkitWebViewBaseKeyPressed), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(controller, "key-released", G_CALLBACK(webkitWebViewBaseKeyReleased), viewWidget, G_CONNECT_SWAPPED);
    gtk_widget_add_controller(viewWidget, controller);

    controller = gtk_event_controller_legacy_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(controller), GTK_PHASE_TARGET);
    g_signal_connect_object(controller, "event", G_CALLBACK(webkitWebViewBaseTouchEvent), viewWidget, G_CONNECT_SWAPPED);
    gtk_widget_add_controller(viewWidget, GTK_EVENT_CONTROLLER(controller));

    auto* gesture = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), 0);
    gtk_gesture_single_set_exclusive(GTK_GESTURE_SINGLE(gesture), TRUE);
    g_signal_connect_object(gesture, "pressed", G_CALLBACK(webkitWebViewBaseButtonPressed), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(gesture, "released", G_CALLBACK(webkitWebViewBaseButtonReleased), viewWidget, G_CONNECT_SWAPPED);
    gtk_widget_add_controller(viewWidget, GTK_EVENT_CONTROLLER(gesture));
#endif

#if ENABLE(TOUCH_EVENTS)
#if USE(GTK4)
    priv->touchClaimGesture = gtk_gesture_drag_new();
    gtk_widget_add_controller(viewWidget, GTK_EVENT_CONTROLLER(priv->touchClaimGesture));
#else
    priv->touchClaimGesture = gtk_gesture_drag_new(viewWidget);
    g_object_set_data_full(G_OBJECT(viewWidget), "wk-view-touch-claim-gesture", priv->touchClaimGesture, g_object_unref);
#endif
    gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(priv->touchClaimGesture), TRUE);
    g_signal_connect_object(priv->touchClaimGesture, "drag-update", G_CALLBACK(webkitWebViewBaseTouchClaimGestureUpdate), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->touchClaimGesture, "cancel", G_CALLBACK(webkitWebViewBaseTouchClaimGestureCancel), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->touchClaimGesture, "sequence-state-changed", G_CALLBACK(webkitWebViewBaseTouchClaimGestureSequenceStateChanged), viewWidget, G_CONNECT_SWAPPED);
#endif

#if USE(GTK4)
    priv->touchpadZoomGesture = gtk_gesture_zoom_new();
    gtk_widget_add_controller(viewWidget, GTK_EVENT_CONTROLLER(priv->touchpadZoomGesture));
#else
    priv->touchpadZoomGesture = gtk_gesture_zoom_new(viewWidget);
    g_object_set_data_full(G_OBJECT(viewWidget), "wk-view-zoom-gesture", priv->touchpadZoomGesture, g_object_unref);
#endif
    g_signal_connect_object(priv->touchpadZoomGesture, "begin", G_CALLBACK(webkitWebViewBaseZoomBegin), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->touchpadZoomGesture, "scale-changed", G_CALLBACK(webkitWebViewBaseZoomChanged), viewWidget, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->touchpadZoomGesture, "end", G_CALLBACK(webkitWebViewBaseZoomEnd), viewWidget, G_CONNECT_SWAPPED);

    priv->displayID = ScreenManager::singleton().primaryDisplayID();
}

static void webkit_web_view_base_class_init(WebKitWebViewBaseClass* webkitWebViewBaseClass)
{
    GtkWidgetClass* widgetClass = GTK_WIDGET_CLASS(webkitWebViewBaseClass);
    widgetClass->realize = webkitWebViewBaseRealize;
    widgetClass->unrealize = webkitWebViewBaseUnrealize;
#if USE(GTK4)
    widgetClass->snapshot = webkitWebViewBaseSnapshot;
#else
    widgetClass->draw = webkitWebViewBaseDraw;
#endif
    widgetClass->size_allocate = webkitWebViewBaseSizeAllocate;
#if USE(GTK4)
    widgetClass->measure = webkitWebViewBaseMeasure;
#else
    widgetClass->get_preferred_width = webkitWebViewBaseGetPreferredWidth;
    widgetClass->get_preferred_height = webkitWebViewBaseGetPreferredHeight;
#endif
    widgetClass->map = webkitWebViewBaseMap;
    widgetClass->unmap = webkitWebViewBaseUnmap;
#if USE(GTK4)
    widgetClass->move_focus = webkitWebViewBaseMoveFocus;
#else
    widgetClass->focus = webkitWebViewBaseFocus;
#endif
#if USE(GTK4)
    widgetClass->grab_focus = webkitWebViewBaseGrabFocus;
#else
    widgetClass->focus_in_event = webkitWebViewBaseFocusInEvent;
    widgetClass->focus_out_event = webkitWebViewBaseFocusOutEvent;
    widgetClass->key_press_event = webkitWebViewBaseKeyPressEvent;
    widgetClass->key_release_event = webkitWebViewBaseKeyReleaseEvent;
    widgetClass->button_press_event = webkitWebViewBaseButtonPressEvent;
    widgetClass->button_release_event = webkitWebViewBaseButtonReleaseEvent;
    widgetClass->scroll_event = webkitWebViewBaseScrollEvent;
#if ENABLE(CONTEXT_MENUS)
    widgetClass->popup_menu = webkitWebViewBasePopupMenu;
#endif // ENABLE(CONTEXT_MENUS)
    widgetClass->motion_notify_event = webkitWebViewBaseMotionNotifyEvent;
    widgetClass->enter_notify_event = webkitWebViewBaseCrossingNotifyEvent;
    widgetClass->leave_notify_event = webkitWebViewBaseCrossingNotifyEvent;
#endif
#if ENABLE(TOUCH_EVENTS) && !USE(GTK4)
    widgetClass->touch_event = webkitWebViewBaseTouchEvent;
#endif
    widgetClass->query_tooltip = webkitWebViewBaseQueryTooltip;
#if !USE(GTK4)
    widgetClass->get_accessible = webkitWebViewBaseGetAccessible;
#endif
#if USE(GTK4)
    widgetClass->root = webkitWebViewBaseRoot;
    widgetClass->unroot = webkitWebViewBaseUnroot;
#else
    widgetClass->hierarchy_changed = webkitWebViewBaseHierarchyChanged;
#endif
#if USE(GTK4)
    widgetClass->css_changed = webkitWebViewBaseCssChanged;
#else
    widgetClass->style_updated = webkitWebViewBaseStyleUpdated;
#endif

    GObjectClass* gobjectClass = G_OBJECT_CLASS(webkitWebViewBaseClass);
    gobjectClass->constructed = webkitWebViewBaseConstructed;
    gobjectClass->dispose = webkitWebViewBaseDispose;

#if !USE(GTK4)
    GtkContainerClass* containerClass = GTK_CONTAINER_CLASS(webkitWebViewBaseClass);
    containerClass->add = webkitWebViewBaseContainerAdd;
    containerClass->remove = webkitWebViewBaseContainerRemove;
    containerClass->forall = webkitWebViewBaseContainerForall;
#endif

    // Before creating a WebKitWebViewBasePriv we need to be sure that WebKit is started.
    // Usually starting a context triggers webkitInitialize, but in case
    // we create a view without asking before for a default_context we get a crash.
    WebKit::webkitInitialize();

    gtk_widget_class_set_css_name(widgetClass, "webkitwebview");
}

WebKitWebViewBase* webkitWebViewBaseCreate(const API::PageConfiguration& configuration)
{
    WebKitWebViewBase* webkitWebViewBase = WEBKIT_WEB_VIEW_BASE(g_object_new(WEBKIT_TYPE_WEB_VIEW_BASE, nullptr));
    webkitWebViewBaseCreateWebPage(webkitWebViewBase, configuration.copy());
    return webkitWebViewBase;
}

WebPageProxy* webkitWebViewBaseGetPage(WebKitWebViewBase* webkitWebViewBase)
{
    return webkitWebViewBase->priv->pageProxy.get();
}

double webkitWebViewBaseGetPageScale(WebKitWebViewBase* webkitWebViewBase)
{
    return webkitWebViewBase->priv->pageScaleFactor;
}

static void deviceScaleFactorChanged(WebKitWebViewBase* webkitWebViewBase)
{
    webkitWebViewBase->priv->pageProxy->setIntrinsicDeviceScaleFactor(gtk_widget_get_scale_factor(GTK_WIDGET(webkitWebViewBase)));
    refreshInternalScaling(webkitWebViewBase);
}

void webkitWebViewBaseCreateWebPage(WebKitWebViewBase* webkitWebViewBase, Ref<API::PageConfiguration>&& configuration)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;

    WebProcessPool& processPool = configuration->processPool();
    priv->pageProxy = processPool.createWebPage(*priv->pageClient, WTF::move(configuration));
    priv->pageProxy->setIntrinsicDeviceScaleFactor(gtk_widget_get_scale_factor(GTK_WIDGET(webkitWebViewBase)));
    priv->acceleratedBackingStore = AcceleratedBackingStore::create(*priv->pageProxy);

    auto& pageConfiguration = priv->pageProxy->configuration();
    priv->pageProxy->initializeWebPage(pageConfiguration.openedSite(), pageConfiguration.initialSandboxFlags(), pageConfiguration.initialReferrerPolicy());

    if (priv->displayID)
        priv->pageProxy->windowScreenDidChange(priv->displayID);

    refreshInternalScaling(webkitWebViewBase);
    // We attach this here, because changes in scale factor are passed directly to the page proxy.
    g_signal_connect(webkitWebViewBase, "notify::scale-factor", G_CALLBACK(deviceScaleFactorChanged), nullptr);

    SystemSettings::singleton().addObserver([webkitWebViewBase](const SystemSettings::State& state) mutable {
        if (state.xftDPI)
            refreshInternalScaling(webkitWebViewBase);
        if (state.themeName || state.darkMode)
            webkitWebViewBase->priv->pageProxy->effectiveAppearanceDidChange();
    }, webkitWebViewBase);
}

void webkitWebViewBaseSetTooltipText(WebKitWebViewBase* webViewBase, const String& tooltip)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (!tooltip.isEmpty()) {
        priv->tooltipText = makeUTF8CString(tooltip);
        gtk_widget_set_has_tooltip(GTK_WIDGET(webViewBase), TRUE);
    } else {
        priv->tooltipText = ""_s;
        gtk_widget_set_has_tooltip(GTK_WIDGET(webViewBase), FALSE);
    }

    gtk_widget_trigger_tooltip_query(GTK_WIDGET(webViewBase));
}

void webkitWebViewBaseSetTooltipArea(WebKitWebViewBase* webViewBase, const IntRect& tooltipArea)
{
    webViewBase->priv->tooltipArea = tooltipArea;
}

void webkitWebViewBaseSetMouseIsOverScrollbar(WebKitWebViewBase* webViewBase, WebHitTestResultData::IsScrollbar isScrollbar)
{
    webViewBase->priv->mouseIsOverScrollbar = isScrollbar;
}

#if ENABLE(DRAG_SUPPORT)
void webkitWebViewBaseStartDrag(WebKitWebViewBase* webViewBase, SelectionData&& selectionData, OptionSet<DragOperation> dragOperationMask, RefPtr<ShareableBitmap>&& image, IntPoint&& dragImageHotspot)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

#if !USE(GTK4)
    // A drag starting should prevent a double-click from happening. This might
    // happen if a drag is followed very quickly by another click (like in the WTR).
    priv->clickCounter.reset();
#endif

    auto& mouseEventQueue = priv->pageProxy->mouseEventQueue();
    if (!mouseEventQueue.isEmpty() && !mouseEventQueue.first()->nativeEvent()) {
        priv->synthesizedDragSession.begin(*priv->pageProxy, WTF::move(selectionData), dragOperationMask);
        return;
    }

    if (!priv->dragSource)
        priv->dragSource = makeUnique<DragSource>(GTK_WIDGET(webViewBase));

    priv->dragSource->begin(WTF::move(selectionData), dragOperationMask, WTF::move(image), WTF::move(dragImageHotspot));
}

void webkitWebViewBaseDidPerformDragControllerAction(WebKitWebViewBase* webViewBase)
{
    webViewBase->priv->dropTarget->didPerformAction();
}
#endif // ENABLE(DRAG_SUPPORT)

void webkitWebViewBasePropagateKeyEvent(WebKitWebViewBase* webkitWebViewBase, GdkEvent* event)
{
#if USE(GTK4)
    webkitWebViewBase->priv->keyEventsToPropagate.append(event);
    // Note: the docs for gdk_display_put_event lie - this adds to the end of the queue, not the front.
    gdk_display_put_event(gtk_widget_get_display(GTK_WIDGET(webkitWebViewBase)), event);
#else
    webkitWebViewBase->priv->shouldForwardNextKeyEvent = true;
    gtk_main_do_event(event);
#endif
}

void webkitWebViewBasePropagateWheelEvent(WebKitWebViewBase* webkitWebViewBase, GdkEvent* event)
{
#if USE(GTK4)
    webkitWebViewBase->priv->wheelEventsToPropagate.append(event);
    // Note: the docs for gdk_display_put_event lie - this adds to the end of the queue, not the front.
    gdk_display_put_event(gtk_widget_get_display(GTK_WIDGET(webkitWebViewBase)), event);
#else
    webkitWebViewBase->priv->shouldForwardNextWheelEvent = true;
    gtk_main_do_event(event);
#endif
}

#if ENABLE(FULLSCREEN_API)
static bool webkitWebViewBaseToplevelOnScreenWindowIsFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    return priv->toplevelOnScreenWindow && priv->toplevelOnScreenWindow->isFullscreen();
}

void webkitWebViewBaseWillEnterFullScreen(WebKitWebViewBase* webkitWebViewBase, CompletionHandler<void(bool)>&& completionHandler)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    ASSERT(priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::NotInFullscreen);
    completionHandler(true);
    priv->fullScreenState = WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen;
}

void webkitWebViewBaseEnterFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    ASSERT(priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen);

    if (webkitWebViewBaseToplevelOnScreenWindowIsFullScreen(webkitWebViewBase)) {
        priv->windowWasAlreadyInFullScreen = true;
        webkitWebViewBaseDidEnterFullScreen(webkitWebViewBase);
        return;
    }

    priv->windowWasAlreadyInFullScreen = false;

    if (priv->toplevelOnScreenWindow)
        gtk_window_fullscreen(priv->toplevelOnScreenWindow->window());
}

static void webkitWebViewBaseDidEnterFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    ASSERT(priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen);
    // FIXME: Call CompletionHandler from PageClientImpl::beganEnterFullScreen here.
    priv->fullScreenState = WebFullScreenManagerProxy::FullscreenState::InFullscreen;
    priv->sleepDisabler = PAL::SleepDisabler::create(String::fromUTF8(_("Website running in fullscreen mode")), PAL::SleepDisabler::Type::Display);
}

void webkitWebViewBaseWillExitFullScreen(WebKitWebViewBase* webkitWebViewBase, CompletionHandler<void()>&& completionHandler)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    ASSERT(priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen || priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::InFullscreen);
    completionHandler();
    priv->fullScreenState = WebFullScreenManagerProxy::FullscreenState::ExitingFullscreen;
}

void webkitWebViewBaseExitFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    ASSERT(priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::ExitingFullscreen);

    if (!webkitWebViewBaseToplevelOnScreenWindowIsFullScreen(webkitWebViewBase) || priv->windowWasAlreadyInFullScreen) {
        webkitWebViewBaseDidExitFullScreen(webkitWebViewBase);
        return;
    }

    if (priv->toplevelOnScreenWindow)
        gtk_window_unfullscreen(priv->toplevelOnScreenWindow->window());
}

static void webkitWebViewBaseDidExitFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    ASSERT(priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::ExitingFullscreen);
    priv->fullScreenState = WebFullScreenManagerProxy::FullscreenState::NotInFullscreen;
    priv->sleepDisabler = nullptr;
}

static void webkitWebViewBaseRequestExitFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    ASSERT(priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen || priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::InFullscreen);
    if (auto* fullScreenManagerProxy = priv->pageProxy->fullScreenManager())
        fullScreenManagerProxy->requestExitFullScreen();
}

bool webkitWebViewBaseIsFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    return priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen || priv->fullScreenState == WebFullScreenManagerProxy::FullscreenState::InFullscreen;

}
#endif // ENABLE(FULLSCREEN_API)

void webkitWebViewBaseSetInspectorViewSize(WebKitWebViewBase* webkitWebViewBase, unsigned size)
{
    if (webkitWebViewBase->priv->inspectorViewSize == size)
        return;
    webkitWebViewBase->priv->inspectorViewSize = size;
    if (webkitWebViewBase->priv->inspectorView)
        gtk_widget_queue_resize_no_redraw(GTK_WIDGET(webkitWebViewBase));
}

#if ENABLE(CONTEXT_MENUS)
void webkitWebViewBaseSetActiveContextMenuProxy(WebKitWebViewBase* webkitWebViewBase, WebContextMenuProxyGtk* contextMenuProxy)
{
    webkitWebViewBase->priv->activeContextMenuProxy = contextMenuProxy;
    g_signal_connect(contextMenuProxy->gtkWidget(), WebContextMenuProxyGtk::widgetDismissedSignal, G_CALLBACK(+[](GtkWidget* widget, WebKitWebViewBase* webViewBase) {
        if (webViewBase->priv->activeContextMenuProxy && webViewBase->priv->activeContextMenuProxy->gtkWidget() == widget)
            webViewBase->priv->activeContextMenuProxy = nullptr;
    }), webkitWebViewBase);
}

WebContextMenuProxyGtk* webkitWebViewBaseGetActiveContextMenuProxy(WebKitWebViewBase* webkitWebViewBase)
{
    return webkitWebViewBase->priv->activeContextMenuProxy;
}

#if USE(GTK4)
GRefPtr<GdkEvent> webkitWebViewBaseTakeContextMenuEvent(WebKitWebViewBase* webkitWebViewBase)
{
    return std::exchange(webkitWebViewBase->priv->contextMenuEvent, nullptr);
}
#else
GUniquePtr<GdkEvent> webkitWebViewBaseTakeContextMenuEvent(WebKitWebViewBase* webkitWebViewBase)
{
    return WTF::move(webkitWebViewBase->priv->contextMenuEvent);
}
#endif
#endif // ENABLE(CONTEXT_MENUS)

void webkitWebViewBaseSetFocus(WebKitWebViewBase* webViewBase, bool focused)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (!priv->shouldNotifyFocusEvents)
        return;
    if ((focused && priv->activityState & ActivityState::IsFocused) || (!focused && !(priv->activityState & ActivityState::IsFocused)))
        return;

    OptionSet<ActivityState> flagsToUpdate { ActivityState::IsFocused };
    if (focused) {
        priv->activityState.add(ActivityState::IsFocused);

        // If the view has received the focus and the window is not active
        // mark the current window as active now. This can happen if the
        // toplevel window is a GTK_WINDOW_POPUP and the focus has been
        // set programatically like WebKitTestRunner does, because POPUP
        // can't be focused.
        if (!(priv->activityState & ActivityState::WindowIsActive)) {
            priv->activityState.add(ActivityState::WindowIsActive);
            flagsToUpdate.add(ActivityState::WindowIsActive);
        }
    } else
        priv->activityState.remove(ActivityState::IsFocused);

    priv->pageProxy->activityStateDidChange(flagsToUpdate);
}

void webkitWebViewBaseSetEditable(WebKitWebViewBase* webViewBase, bool editable)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->pageProxy->setEditable(editable);
}

IntSize webkitWebViewBaseGetViewSize(WebKitWebViewBase* webViewBase)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    int width = priv->viewSize.width();
    int height = priv->viewSize.height();

    // First try the widget's own size. If it's already allocated,
    // everything is fine and we'll just use that.
    if (width > 0 || height > 0)
        return IntSize(width, height);

    GtkWidget* parent = gtk_widget_get_parent(GTK_WIDGET(webViewBase));

    // If it's not allocated, then its size will be 0. This can be a problem
    // if the web view is loaded in background and the container doesn't
    // allocate non-visible children: e.g. GtkNotebook in GTK3 does allocate
    // them, but GtkStack, and so GtkNotebook in GTK4 and HdyTabView don't.
    // See https://gitlab.gnome.org/GNOME/epiphany/-/issues/1532
    // In that case we go up through the hierarchy and try to find a parent
    // with non-0 size.
    while (parent) {
#if USE(GTK4)
        width = gtk_widget_get_width(parent);
        height = gtk_widget_get_height(parent);

        if (width > 0 || height > 0)
#else
        width = gtk_widget_get_allocated_width(parent);
        height = gtk_widget_get_allocated_height(parent);

        // The default widget size in GTK3 is 1x1, not 0x0.
        if (width > 1 || height > 1)
#endif
            return IntSize(width, height);

        parent = gtk_widget_get_parent(parent);
    }

    // If there was no such a parent, it's likely the widget widget isn't
    // in a window, or the whole window isn't mapped. No point in trying
    // in this case.

    return IntSize();
}

bool webkitWebViewBaseIsInWindowActive(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->activityState.contains(ActivityState::WindowIsActive);
}

bool webkitWebViewBaseIsFocused(WebKitWebViewBase* webViewBase)
{
#if ENABLE(DEVELOPER_MODE)
    // Xvfb doesn't support toplevel focus, so the view is never focused. We consider it to tbe focused when
    // its window is marked as active.
    if (Display::singleton().isX11()) {
        if (!g_strcmp0(g_getenv("UNDER_XVFB"), "yes") && webViewBase->priv->activityState.contains(ActivityState::WindowIsActive))
            return true;
    }
#endif
    return webViewBase->priv->activityState.contains(ActivityState::IsFocused);
}

bool webkitWebViewBaseIsVisible(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->activityState.contains(ActivityState::IsVisible);
}

bool webkitWebViewBaseIsInWindow(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->activityState.contains(ActivityState::IsInWindow);
}

void webkitWebViewBaseSetInputMethodState(WebKitWebViewBase* webkitWebViewBase, std::optional<InputMethodState>&& state)
{
    webkitWebViewBase->priv->inputMethodFilter.setState(WTF::move(state));
}

void webkitWebViewBaseUpdateTextInputState(WebKitWebViewBase* webkitWebViewBase)
{
    const auto& editorState = webkitWebViewBase->priv->pageProxy->editorState();
    if (editorState.hasPostLayoutAndVisualData()) {
        webkitWebViewBase->priv->inputMethodFilter.notifyCursorRect(editorState.visualData->caretRectAtStart);
        webkitWebViewBase->priv->inputMethodFilter.notifySurrounding(editorState.postLayoutData->surroundingContext, editorState.postLayoutData->surroundingContextCursorPosition,
            editorState.postLayoutData->surroundingContextSelectionPosition);
    }
}

void webkitWebViewBaseSetContentsSize(WebKitWebViewBase* webkitWebViewBase, const IntSize& contentsSize)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    if (priv->contentsSize == contentsSize)
        return;
    priv->contentsSize = contentsSize;
}

void webkitWebViewBaseResetClickCounter(WebKitWebViewBase* webkitWebViewBase)
{
#if !USE(GTK4)
    webkitWebViewBase->priv->clickCounter.reset();
#endif
}

void webkitWebViewBaseEnterAcceleratedCompositingMode(WebKitWebViewBase* webkitWebViewBase, const LayerTreeContext& layerTreeContext)
{
    ASSERT(webkitWebViewBase->priv->acceleratedBackingStore);
    webkitWebViewBase->priv->acceleratedBackingStore->update(layerTreeContext);
}

void webkitWebViewBaseUpdateAcceleratedCompositingMode(WebKitWebViewBase* webkitWebViewBase, const LayerTreeContext& layerTreeContext)
{
    ASSERT(webkitWebViewBase->priv->acceleratedBackingStore);
    webkitWebViewBase->priv->acceleratedBackingStore->update(layerTreeContext);
}

void webkitWebViewBaseExitAcceleratedCompositingMode(WebKitWebViewBase* webkitWebViewBase)
{
    ASSERT(webkitWebViewBase->priv->acceleratedBackingStore);
    webkitWebViewBase->priv->acceleratedBackingStore->update(LayerTreeContext());
}

void webkitWebViewBaseWillSwapWebProcess(WebKitWebViewBase* webkitWebViewBase)
{
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    // The state is of the web process that the page leaves, and the next one may send none.
    priv->inputMethodFilter.setState(std::nullopt);
    if (priv->viewGestureController)
        priv->viewGestureController->disconnectFromProcess();
}

void webkitWebViewBaseDidExitWebProcess(WebKitWebViewBase* webkitWebViewBase)
{
    webkitWebViewBase->priv->inputMethodFilter.setState(std::nullopt);
    webkitWebViewBase->priv->viewGestureController = nullptr;
}

void webkitWebViewBaseDidRelaunchWebProcess(WebKitWebViewBase* webkitWebViewBase)
{
    // Queue a resize to ensure the new DrawingAreaProxy is resized.
    gtk_widget_queue_resize_no_redraw(GTK_WIDGET(webkitWebViewBase));

    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    if (priv->acceleratedBackingStore) {
        auto* drawingArea = static_cast<DrawingAreaProxyCoordinatedGraphics*>(priv->pageProxy->drawingArea());
        priv->acceleratedBackingStore->update(drawingArea->layerTreeContext());
    }
    if (priv->viewGestureController)
        priv->viewGestureController->connectToProcess();
    else {
        priv->viewGestureController = WebKit::ViewGestureController::create(*priv->pageProxy);
        priv->viewGestureController->setSwipeGestureEnabled(priv->isBackForwardNavigationGestureEnabled);
    }
    if (priv->displayID)
        priv->pageProxy->windowScreenDidChange(priv->displayID);
}

void webkitWebViewBasePageClosed(WebKitWebViewBase* webkitWebViewBase)
{
    if (webkitWebViewBase->priv->acceleratedBackingStore)
        webkitWebViewBase->priv->acceleratedBackingStore->update({ });
}

RefPtr<WebKit::ViewSnapshot> webkitWebViewBaseTakeViewSnapshot(WebKitWebViewBase* webkitWebViewBase, std::optional<IntRect>&& clipRect)
{
    WebPageProxy* page = webkitWebViewBase->priv->pageProxy.get();

    IntSize size = clipRect ? clipRect->size() : page->viewSize();
    float deviceScale = page->deviceScaleFactor();
    size.scale(deviceScale);

#if !USE(GTK4)
    RefPtr<cairo_surface_t> surface = adoptRef(cairo_image_surface_create(CAIRO_FORMAT_RGB24, size.width(), size.height()));
    cairo_surface_set_device_scale(surface.get(), deviceScale, deviceScale);

    RefPtr<cairo_t> cr = adoptRef(cairo_create(surface.get()));
    if (clipRect) {
        cairo_translate(cr.get(), -clipRect->x(), -clipRect->y());
        cairo_rectangle(cr.get(), clipRect->x(), clipRect->y(), clipRect->width(), clipRect->height());
        cairo_clip(cr.get());
    }
    webkitWebViewBaseDraw(GTK_WIDGET(webkitWebViewBase), cr.get());

    return ViewSnapshot::create(WTF::move(surface));
#else
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    auto* renderer = gtk_native_get_renderer(GTK_NATIVE(priv->toplevelOnScreenWindow->window()));

    GRefPtr<GtkSnapshot> snapshot = adoptGRef(gtk_snapshot_new());

    if (clipRect) {
        graphene_point_t point = { -static_cast<float>(clipRect->x()), -static_cast<float>(clipRect->y()) };
        graphene_rect_t rect = {
            { static_cast<float>(clipRect->x()), static_cast<float>(clipRect->y()) },
            { static_cast<float>(clipRect->width()), static_cast<float>(clipRect->height()) }
        };

        gtk_snapshot_translate(snapshot.get(), &point);
        gtk_snapshot_push_clip(snapshot.get(), &rect);
    }

    gtk_snapshot_scale(snapshot.get(), deviceScale, deviceScale);
    webkitWebViewBaseSnapshot(GTK_WIDGET(webkitWebViewBase), snapshot.get());

    if (clipRect)
        gtk_snapshot_pop(snapshot.get());

    GRefPtr<GskRenderNode> renderNode = adoptGRef(gtk_snapshot_to_node(snapshot.get()));
    if (!renderNode)
        return nullptr;

    graphene_rect_t viewport = { { 0, 0 }, { static_cast<float>(size.width()), static_cast<float>(size.height()) } };
    GRefPtr<GdkTexture> texture = adoptGRef(gsk_renderer_render_texture(renderer, renderNode.get(), &viewport));

    return ViewSnapshot::create(WTF::move(texture));
#endif
}

void webkitWebViewBaseDidStartProvisionalLoadForMainFrame(WebKitWebViewBase* webkitWebViewBase)
{
#if ENABLE(DRAG_SUPPORT)
    webkitWebViewBase->priv->synthesizedDragSession.cancel(*webkitWebViewBase->priv->pageProxy);
#endif

    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webkitWebViewBase);
    if (controller && controller->isSwipeGestureEnabled())
        controller->didStartProvisionalLoadForMainFrame();
}

void webkitWebViewBaseDidFirstVisuallyNonEmptyLayoutForMainFrame(WebKitWebViewBase* webkitWebViewBase)
{
    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webkitWebViewBase);
    if (controller && controller->isSwipeGestureEnabled())
        controller->didFirstVisuallyNonEmptyLayoutForMainFrame();
}

void webkitWebViewBaseDidFinishNavigation(WebKitWebViewBase* webkitWebViewBase, API::Navigation* navigation)
{
    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webkitWebViewBase);
    if (controller && controller->isSwipeGestureEnabled())
        controller->didFinishNavigation(navigation);
}

void webkitWebViewBaseDidFailNavigation(WebKitWebViewBase* webkitWebViewBase, API::Navigation* navigation)
{
    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webkitWebViewBase);
    if (controller && controller->isSwipeGestureEnabled())
        controller->didFailNavigation(navigation);
}

void webkitWebViewBaseDidSameDocumentNavigationForMainFrame(WebKitWebViewBase* webkitWebViewBase, SameDocumentNavigationType type)
{
    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webkitWebViewBase);
    if (controller && controller->isSwipeGestureEnabled())
        controller->didSameDocumentNavigationForMainFrame(type);
}

void webkitWebViewBaseDidRestoreScrollPosition(WebKitWebViewBase* webkitWebViewBase)
{
    ViewGestureController* controller = webkitWebViewBaseViewGestureController(webkitWebViewBase);
    if (controller && controller->isSwipeGestureEnabled())
        webkitWebViewBase->priv->viewGestureController->didRestoreScrollPosition();
}

#if GTK_CHECK_VERSION(3, 24, 0)
static void emojiChooserEmojiPicked(WebKitWebViewBase* webkitWebViewBase, const char* text)
{
    webkitWebViewBaseCompleteEmojiChooserRequest(webkitWebViewBase, String::fromUTF8(text));
}

static void emojiChooserClosed(WebKitWebViewBase* webkitWebViewBase)
{
    // The emoji chooser first closes the popover and then emits emoji-picked signal, so complete
    // the request if the emoji isn't picked before the next run loop iteration.
    RunLoop::mainSingleton().dispatch([webViewBase = GRefPtr<WebKitWebViewBase>(webkitWebViewBase)] {
        webkitWebViewBaseCompleteEmojiChooserRequest(webViewBase.get(), String { emptyString() });
    });
    webkitWebViewBase->priv->releaseEmojiChooserTimer.startOneShot(2_min);
}
#endif

void webkitWebViewBaseShowEmojiChooser(WebKitWebViewBase* webkitWebViewBase, const IntRect& caretRect, CompletionHandler<void(String&&)>&& completionHandler)
{
#if GTK_CHECK_VERSION(3, 24, 0)
    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    priv->releaseEmojiChooserTimer.stop();

    if (!priv->emojiChooser) {
#if USE(GTK4)
        priv->emojiChooser = gtk_emoji_chooser_new();
        gtk_widget_set_parent(priv->emojiChooser, GTK_WIDGET(webkitWebViewBase));
#else
        priv->emojiChooser = webkitEmojiChooserNew();
        gtk_popover_set_relative_to(GTK_POPOVER(priv->emojiChooser), GTK_WIDGET(webkitWebViewBase));
#endif
        g_signal_connect_swapped(priv->emojiChooser, "emoji-picked", G_CALLBACK(emojiChooserEmojiPicked), webkitWebViewBase);
        g_signal_connect_swapped(priv->emojiChooser, "closed", G_CALLBACK(emojiChooserClosed), webkitWebViewBase);
    }

    priv->emojiChooserCompletionHandler = WTF::move(completionHandler);

    GdkRectangle gdkCaretRect = caretRect;
    gtk_popover_set_pointing_to(GTK_POPOVER(priv->emojiChooser), &gdkCaretRect);
    gtk_popover_popup(GTK_POPOVER(priv->emojiChooser));
#else
    UNUSED_PARAM(webkitWebViewBase);
    UNUSED_PARAM(caretRect);
    completionHandler(String { emptyString() });
#endif
}

#if ENABLE(POINTER_LOCK)
void webkitWebViewBaseRequestPointerLock(WebKitWebViewBase* webViewBase, CompletionHandler<void(bool)>&& completionHandler)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    ASSERT(!priv->pointerLockManager);
    if (!priv->lastMotionEvent)
        priv->lastMotionEvent = MotionEvent(GTK_WIDGET(webViewBase), nullptr);
    priv->pointerLockManager = PointerLockManager::create(*priv->pageProxy, priv->lastMotionEvent->position, priv->lastMotionEvent->globalPosition,
        priv->lastMotionEvent->button, priv->lastMotionEvent->buttons, priv->lastMotionEvent->modifiers);
    if (priv->pointerLockManager->lock())
        return completionHandler(true);

    priv->pointerLockManager = nullptr;
    completionHandler(false);
}

void webkitWebViewBaseDidLosePointerLock(WebKitWebViewBase* webViewBase)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (!priv->pointerLockManager)
        return;

    priv->pointerLockManager->unlock();
    priv->pointerLockManager = nullptr;
}
#endif // ENABLE(POINTER_LOCK)

void webkitWebViewBaseSetInputMethodContext(WebKitWebViewBase* webViewBase, WebKitInputMethodContext* context)
{
    webViewBase->priv->inputMethodFilter.setContext(context);
}

WebKitInputMethodContext* webkitWebViewBaseGetInputMethodContext(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->inputMethodFilter.context();
}

void webkitWebViewBaseSynthesizeCompositionKeyPress(WebKitWebViewBase* webViewBase, const String& text, std::optional<Vector<CompositionUnderline>>&& underlines, std::optional<EditingRange>&& selectionRange)
{
    webViewBase->priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent::create(text, WTF::move(underlines), WTF::move(selectionRange)));
}

static inline OptionSet<WebEventModifier> toWebKitModifiers(unsigned modifiers)
{
    OptionSet<WebEventModifier> webEventModifiers;
    if (modifiers & GDK_CONTROL_MASK)
        webEventModifiers.add(WebEventModifier::ControlKey);
    if (modifiers & GDK_SHIFT_MASK)
        webEventModifiers.add(WebEventModifier::ShiftKey);
    if (modifiers & GDK_MOD1_MASK)
        webEventModifiers.add(WebEventModifier::AltKey);
    if (modifiers & GDK_META_MASK)
        webEventModifiers.add(WebEventModifier::MetaKey);
    if (modifiers & GDK_LOCK_MASK)
        webEventModifiers.add(WebEventModifier::CapsLockKey);
    return webEventModifiers;
}

static inline PointerID primaryPointerForType(const String& pointerType)
{
    if (pointerType == mousePointerEventType())
        return mousePointerID;

    if (pointerType == penPointerEventType())
        return 2;

    return mousePointerID;
}

void webkitWebViewBaseSynthesizeMouseEvent(WebKitWebViewBase* webViewBase, MouseEventType type, unsigned button, unsigned short buttons, int x, int y, unsigned modifiers, int clickCount, const String& pointerType, PlatformMouseEvent::IsTouch isTouchEvent, SyntheticClickType syntheticClickType)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

    if (priv->pointerLockManager) {
        priv->pointerLockManager->didReceiveMotionEvent(FloatPoint(x, y));
        return;
    }

    WebMouseEventButton webEventButton = WebMouseEventButton::None;
    switch (button) {
    case 0:
        webEventButton = WebMouseEventButton::None;
        break;
    case GDK_BUTTON_PRIMARY:
        webEventButton = WebMouseEventButton::Left;
        break;
    case GDK_BUTTON_MIDDLE:
        webEventButton = WebMouseEventButton::Middle;
        break;
    case GDK_BUTTON_SECONDARY:
        webEventButton = WebMouseEventButton::Right;
        break;
    case 8:
        webEventButton = WebMouseEventButton::Back;
        break;
    case 9:
        webEventButton = WebMouseEventButton::Forward;
        break;
    }

    unsigned short webEventButtons = 0;
    if (buttons & GDK_BUTTON1_MASK)
        webEventButtons |= 1;
    if (buttons & GDK_BUTTON2_MASK)
        webEventButtons |= 4;
    if (buttons & GDK_BUTTON3_MASK)
        webEventButtons |= 2;
    if (buttons & GDK_BUTTON4_MASK)
        webEventButtons |= 8;
    if (buttons & GDK_BUTTON5_MASK)
        webEventButtons |= 16;

    std::optional<FloatSize> movementDelta;
    WebEventType webEventType;
    switch (type) {
    case MouseEventType::Press:
        webEventType = WebEventType::MouseDown;
        priv->inputMethodFilter.cancelComposition();
#if !USE(GTK4) && ENABLE(CONTEXT_MENUS)
        if (webEventButton == WebMouseEventButton::Right) {
            GUniquePtr<GdkEvent> event(gdk_event_new(GDK_BUTTON_PRESS));
            event->button.window = gtk_widget_get_window(GTK_WIDGET(webViewBase));
            g_object_ref(event->button.window);
            event->button.time = GDK_CURRENT_TIME;
            event->button.x = x;
            event->button.y = y;
            event->button.axes = 0;
            event->button.state = modifiers;
            event->button.button = button;
            event->button.device = gdk_seat_get_pointer(gdk_display_get_default_seat(gtk_widget_get_display(GTK_WIDGET(webViewBase))));
            int xRoot, yRoot;
            gdk_window_get_root_coords(event->button.window, x, y, &xRoot, &yRoot);
            event->button.x_root = xRoot;
            event->button.y_root = yRoot;
            priv->contextMenuEvent = WTF::move(event);
        }
#endif
        if (!gtk_widget_has_focus(GTK_WIDGET(webViewBase)) && gtk_widget_is_focus(GTK_WIDGET(webViewBase)))
            gtk_widget_grab_focus(GTK_WIDGET(webViewBase));
        break;
    case MouseEventType::Release:
        webEventType = WebEventType::MouseUp;
        if (!gtk_widget_has_focus(GTK_WIDGET(webViewBase)) && gtk_widget_is_focus(GTK_WIDGET(webViewBase)))
            gtk_widget_grab_focus(GTK_WIDGET(webViewBase));
        break;
    case MouseEventType::Motion:
        webEventType = WebEventType::MouseMove;
        if (buttons & GDK_BUTTON1_MASK)
            webEventButton = WebMouseEventButton::Left;
        else if (buttons & GDK_BUTTON2_MASK)
            webEventButton = WebMouseEventButton::Middle;
        else if (buttons & GDK_BUTTON3_MASK)
            webEventButton = WebMouseEventButton::Right;
        else if (buttons & GDK_BUTTON4_MASK)
            webEventButton = WebMouseEventButton::Back;
        else if (buttons & GDK_BUTTON5_MASK)
            webEventButton = WebMouseEventButton::Forward;

        if (priv->lastMotionEvent)
            movementDelta = FloatPoint(x, y) - priv->lastMotionEvent->globalPosition;
        priv->lastMotionEvent = MotionEvent(FloatPoint(x, y), widgetRootCoords(GTK_WIDGET(webViewBase), x, y), webEventButton, webEventButtons, toWebKitModifiers(modifiers));
        break;
    }

    Ref event = NativeWebMouseEvent::create(webEventType, webEventButton, webEventButtons, DoublePoint(x, y),
        widgetRootCoords(GTK_WIDGET(webViewBase), x, y), clickCount, toWebKitModifiers(modifiers), movementDelta,
        primaryPointerForType(pointerType), pointerType.isNull() ? mousePointerEventType() : pointerType, isTouchEvent, static_cast<WebMouseEventSyntheticClickType>(syntheticClickType));
#if ENABLE(DRAG_SUPPORT)
    if (isTouchEvent == PlatformMouseEvent::IsTouch::No && priv->synthesizedDragSession.handleMouseEvent(*priv->pageProxy, event))
        return;
#endif
    priv->pageProxy->handleMouseEvent(WTF::move(event));
}

void webkitWebViewBaseSynthesizeKeyEvent(WebKitWebViewBase* webViewBase, KeyEventType type, unsigned keyval, unsigned modifiers, ShouldTranslateKeyboardState shouldTranslate)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

    auto keycode = widgetKeyvalToKeycode(GTK_WIDGET(webViewBase), keyval);
    bool isAutoRepeat = type == KeyEventType::Press && priv->keyAutoRepeatHandler.keyPress(keycode);

    if (type != KeyEventType::Release) {
        if (auto* popupMenu = priv->pageProxy->activePopupMenu()) {
            auto* gtkPopupMenu = static_cast<WebPopupMenuProxyGtk*>(popupMenu);
            if (gtkPopupMenu->handleKeyPress(keyval, GDK_CURRENT_TIME))
                return;

            if (keyval == GDK_KEY_Return) {
                gtkPopupMenu->activateSelectedItem();
                return;
            }
        }

#if ENABLE(FULLSCREEN_API)
        if (webkitWebViewBaseIsFullScreen(webViewBase)) {
            switch (keyval) {
            case GDK_KEY_Escape:
            case GDK_KEY_f:
            case GDK_KEY_F:
                webkitWebViewBaseRequestExitFullScreen(webViewBase);
                return;
            default:
                break;
            }
        }
#endif

#if !USE(GTK4) && ENABLE(CONTEXT_MENUS)
        if (priv->activeContextMenuProxy && keyval == GDK_KEY_Escape) {
            gtk_menu_shell_deactivate(GTK_MENU_SHELL(priv->activeContextMenuProxy->gtkWidget()));
            return;
        }

        if (keyval == GDK_KEY_Menu) {
            GUniquePtr<GdkEvent> event(gdk_event_new(GDK_KEY_PRESS));
            event->key.window = gtk_widget_get_window(GTK_WIDGET(webViewBase));
            g_object_ref(event->key.window);
            event->key.time = GDK_CURRENT_TIME;
            event->key.keyval = keyval;
            event->key.state = modifiers;
            gdk_event_set_device(event.get(), gdk_seat_get_keyboard(gdk_display_get_default_seat(gtk_widget_get_display(GTK_WIDGET(webViewBase)))));
            priv->contextMenuEvent = WTF::move(event);
            priv->pageProxy->handleContextMenuKeyEvent();
            return;
        }
#endif
    }

    if (modifiers && shouldTranslate == ShouldTranslateKeyboardState::Yes) {
        auto* display = gtk_widget_get_display(GTK_WIDGET(webViewBase));
#if USE(GTK4)
        gdk_display_translate_key(display, keycode, static_cast<GdkModifierType>(modifiers), 0, &keyval, nullptr, nullptr, nullptr);
#else
        gdk_keymap_translate_keyboard_state(gdk_keymap_get_for_display(display), keycode, static_cast<GdkModifierType>(modifiers), 0, &keyval, nullptr, nullptr, nullptr);
#endif
    }
    auto webEventModifiers = toWebKitModifiers(modifiers);

    if (type != KeyEventType::Release) {
        // Modifier masks are set different in X than other platforms. This code makes WebKitGTK
        // to behave similar to other platforms and other browsers under X (see http://crbug.com/127142#c8).
        switch (keyval) {
        case GDK_KEY_Control_L:
        case GDK_KEY_Control_R:
            webEventModifiers.add(WebEventModifier::ControlKey);
            break;
        case GDK_KEY_Shift_L:
        case GDK_KEY_Shift_R:
            webEventModifiers.add(WebEventModifier::ShiftKey);
            break;
        case GDK_KEY_Alt_L:
        case GDK_KEY_Alt_R:
            webEventModifiers.add(WebEventModifier::AltKey);
            break;
        case GDK_KEY_Meta_L:
        case GDK_KEY_Meta_R:
            webEventModifiers.add(WebEventModifier::MetaKey);
            break;
        case GDK_KEY_Caps_Lock:
            webEventModifiers.add(WebEventModifier::CapsLockKey);
            break;
        }

        auto filterResult = priv->inputMethodFilter.filterKeyEvent(GDK_KEY_PRESS, keyval, keycode, modifiers);
        if (!filterResult.handled) {
            priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent::create(
                WebEventType::KeyDown,
                filterResult.keyText.isNull() ? WebKeyboardEvent::singleCharacterStringForGdkKeyval(keyval) : filterResult.keyText,
                WebKeyboardEvent::keyValueStringForGdkKeyval(keyval),
                WebKeyboardEvent::keyCodeStringForGdkKeycode(keycode),
                WebKeyboardEvent::keyIdentifierForGdkKeyval(keyval),
                WebKeyboardEvent::windowsKeyCodeForGdkKeyval(keyval),
                static_cast<int>(keyval),
                priv->keyBindingTranslator.commandsForKeyval(keyval, modifiers),
                isAutoRepeat,
                keyval >= GDK_KEY_KP_Space && keyval <= GDK_KEY_KP_9,
                webEventModifiers));
        }
    }

    if (type != KeyEventType::Press) {
        if (!priv->inputMethodFilter.filterKeyEvent(GDK_KEY_RELEASE, keyval, keycode, modifiers).handled) {
            priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent::create(
                WebEventType::KeyUp,
                WebKeyboardEvent::singleCharacterStringForGdkKeyval(keyval),
                WebKeyboardEvent::keyValueStringForGdkKeyval(keyval),
                WebKeyboardEvent::keyCodeStringForGdkKeycode(keycode),
                WebKeyboardEvent::keyIdentifierForGdkKeyval(keyval),
                WebKeyboardEvent::windowsKeyCodeForGdkKeyval(keyval),
                static_cast<int>(keyval),
                { },
                false,
                keyval >= GDK_KEY_KP_Space && keyval <= GDK_KEY_KP_9,
                webEventModifiers));
        }
    }

    if (type == KeyEventType::Release)
        priv->keyAutoRepeatHandler.keyRelease();
}

static inline WebWheelEvent::Phase toWebKitWheelEventPhase(WheelEventPhase phase)
{
    switch (phase) {
    case WheelEventPhase::NoPhase:
        return WebWheelEvent::Phase::None;
    case WheelEventPhase::Began:
        return WebWheelEvent::Phase::Began;
    case WheelEventPhase::Changed:
        return WebWheelEvent::Phase::Changed;
    case WheelEventPhase::Ended:
        return WebWheelEvent::Phase::Ended;
    case WheelEventPhase::Cancelled:
        return WebWheelEvent::Phase::Cancelled;
    case WheelEventPhase::MayBegin:
        return WebWheelEvent::Phase::MayBegin;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

void webkitWebViewBaseSynthesizeWheelEvent(WebKitWebViewBase* webViewBase, double deltaX, double deltaY, int x, int y, WheelEventPhase phase, WheelEventPhase momentumPhase, bool hasPreciseDeltas)
{
    webkitWebViewBaseSynthesizeWheelEvent(webViewBase, nullptr, deltaX, deltaY, x, y, phase, momentumPhase, hasPreciseDeltas);
}

void webkitWebViewBaseSynthesizeWheelEvent(WebKitWebViewBase* webViewBase, const GdkEvent* event, double deltaX, double deltaY, int x, int y, WheelEventPhase phase, WheelEventPhase momentumPhase, bool hasPreciseDeltas)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

    FloatSize wheelTicks(deltaX, deltaY);
    FloatSize delta(wheelTicks);
    if (!hasPreciseDeltas)
        delta.scale(static_cast<float>(Scrollbar::pixelsPerLineStep()));

    priv->pageProxy->handleNativeWheelEvent(NativeWebWheelEvent::create(const_cast<GdkEvent*>(event), { x, y }, widgetRootCoords(GTK_WIDGET(webViewBase), x, y),
        delta, wheelTicks, toWebKitWheelEventPhase(phase), toWebKitWheelEventPhase(momentumPhase), true));
}

#if ENABLE(TOUCH_EVENTS)
static WebPlatformTouchPoint::State toWebPlatformTouchPointState(SyntheticTouchPoint::State state)
{
    switch (state) {
    case SyntheticTouchPoint::State::Stationary:
        return WebPlatformTouchPoint::State::Stationary;
    case SyntheticTouchPoint::State::Pressed:
        return WebPlatformTouchPoint::State::Pressed;
    case SyntheticTouchPoint::State::Moved:
        return WebPlatformTouchPoint::State::Moved;
    case SyntheticTouchPoint::State::Released:
        return WebPlatformTouchPoint::State::Released;
    case SyntheticTouchPoint::State::Cancelled:
        return WebPlatformTouchPoint::State::Cancelled;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

void webkitWebViewBaseSynthesizeTouchEvent(WebKitWebViewBase* webViewBase, TouchEventType type, Vector<SyntheticTouchPoint>&& points, unsigned modifiers)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->dialog)
        return;

    WebEventType webEventType;
    switch (type) {
    case TouchEventType::Start:
        webEventType = WebEventType::TouchStart;
        break;
    case TouchEventType::Move:
        webEventType = WebEventType::TouchMove;
        break;
    case TouchEventType::End:
        webEventType = WebEventType::TouchEnd;
        break;
    case TouchEventType::Cancel:
        webEventType = WebEventType::TouchCancel;
        break;
    }

    auto touchPoints = points.map([widget = GTK_WIDGET(webViewBase)](const SyntheticTouchPoint& point) -> WebPlatformTouchPoint {
        auto rootCoords = widgetRootCoords(widget, point.x, point.y);
        return WebPlatformTouchPoint(point.id, toWebPlatformTouchPointState(point.state), DoublePoint(rootCoords.x(), rootCoords.y()), DoublePoint(point.x, point.y));
    });

    priv->pageProxy->handleTouchEvent(nullptr, NativeWebTouchEvent::create(webEventType, toWebKitModifiers(modifiers), WTF::move(touchPoints)));
}
#endif // ENABLE(TOUCH_EVENTS)

void webkitWebViewBaseMakeBlank(WebKitWebViewBase* webViewBase, bool makeBlank)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    if (priv->isBlank == makeBlank)
        return;

    priv->isBlank = makeBlank;
    gtk_widget_queue_draw(GTK_WIDGET(webViewBase));
}

void webkitWebViewBaseSetShouldNotifyFocusEvents(WebKitWebViewBase* webViewBase, bool shouldNotifyFocusEvents)
{
    webViewBase->priv->shouldNotifyFocusEvents = shouldNotifyFocusEvents;
}

void webkitWebViewBaseCallAfterNextPresentationUpdate(WebKitWebViewBase* webViewBase, CompletionHandler<void()>&& callback)
{
    webViewBase->priv->nextPresentationUpdateCallbacks.insert(0, WTF::move(callback));
}

#if USE(GTK4)
void webkitWebViewBaseSetPlugID(WebKitWebViewBase* webViewBase, const String& plugID)
{
#ifdef GTK_ACCESSIBILITY_ATSPI
    WebKitWebViewBasePrivate* priv = webViewBase->priv;

    if (priv->socketAccessible) {
        gtk_accessible_set_accessible_parent(priv->socketAccessible.get(), nullptr, nullptr);
        priv->socketAccessible = nullptr;
    }

    Vector<String> tokens = plugID.split(':');
    RELEASE_ASSERT(tokens.size() == 2);

    GUniqueOutPtr<GError> error;

    auto plugBusName = makeUTF8CString(tokens[0]);
    RELEASE_ASSERT(g_dbus_is_name(plugBusName.legacyCStringPointer()));

    auto busName = makeUTF8CString(g_dbus_is_unique_name(plugBusName.legacyCStringPointer()) ? ":"_s : ""_s, tokens[0]);

    priv->socketAccessible = adoptGRef(gtk_at_spi_socket_new(busName.legacyCStringPointer(), makeUTF8CString(tokens[1]).legacyCStringPointer(), &error.outPtr()));

    if (priv->socketAccessible) {
        auto* widget = gtk_widget_get_first_child(GTK_WIDGET(webViewBase));
        gtk_accessible_set_accessible_parent(priv->socketAccessible.get(), GTK_ACCESSIBLE(webViewBase), GTK_ACCESSIBLE(widget));
    } else
        g_warning("Error creating WebKitWebView a11y socket: %s", error->message);
#else
    UNUSED_PARAM(webViewBase);
    UNUSED_PARAM(plugID);
#endif // GTK_ACCESSIBILITY_ATSPI
}
#endif

RendererBufferDescription webkitWebViewBaseGetRendererBufferDescription(WebKitWebViewBase* webViewBase)
{
    auto* drawingArea = static_cast<DrawingAreaProxyCoordinatedGraphics*>(webViewBase->priv->pageProxy->drawingArea());
    if (!drawingArea)
        return { };

    return webViewBase->priv->acceleratedBackingStore->bufferDescription();
}

static SkImage* webkitWebViewBaseSnapshotFromWidget(GtkWidget* view)
{
    while (g_main_context_pending(nullptr))
        g_main_context_iteration(nullptr, TRUE);

    if (!gtk_widget_get_realized(view))
        return nullptr;

#if USE(GTK4)
    int width = gtk_widget_get_width(view);
    int height = gtk_widget_get_height(view);
#else
    int width = gtk_widget_get_allocated_width(view);
    int height = gtk_widget_get_allocated_height(view);
#endif

    if (width <= 0 || height <= 0)
        return nullptr;

    RefPtr<cairo_surface_t> surface = adoptRef(cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height));
    RefPtr<cairo_t> cr = adoptRef(cairo_create(surface.get()));

#if USE(GTK4)
    GRefPtr<GdkPaintable> paintable = adoptGRef(gtk_widget_paintable_new(view));
    auto* snapshot = gtk_snapshot_new();
    gdk_paintable_snapshot(paintable.get(), snapshot, width, height);
    if (auto* node = gtk_snapshot_free_to_node(snapshot)) {
        gsk_render_node_draw(node, cr.get());
        gsk_render_node_unref(node);
    }
#else
    gtk_widget_draw(view, cr.get());
#endif

    cairo_surface_flush(surface.get());
    auto imageInfo = SkImageInfo::MakeN32Premul(cairo_image_surface_get_width(surface.get()), cairo_image_surface_get_height(surface.get()), SkColorSpace::MakeSRGB());
    SkPixmap pixmap(imageInfo, cairo_image_surface_get_data(surface.get()), cairo_image_surface_get_stride(surface.get()));
    return SkImages::RasterFromPixmap(pixmap, [](const void*, void* context) {
        cairo_surface_destroy(static_cast<cairo_surface_t*>(context));
    }, surface.leakRef()).release();
}

SkImage* webkitWebViewBaseSnapshotForTesting(WebKitWebViewBase* webViewBase)
{
    auto* drawingArea = static_cast<DrawingAreaProxyCoordinatedGraphics*>(webViewBase->priv->pageProxy->drawingArea());
    if (!drawingArea)
        return webkitWebViewBaseSnapshotFromWidget(GTK_WIDGET(webViewBase));

    if (auto image = webViewBase->priv->acceleratedBackingStore->bufferAsNativeImageForTesting()) {
        if (sk_sp<SkImage> skImage = image->platformImage())
            return skImage.release();
    }

    return webkitWebViewBaseSnapshotFromWidget(GTK_WIDGET(webViewBase));
}

#if USE(GTK4)
static GRefPtr<GdkCursor> fallbackCursor()
{
    static NeverDestroyed<GRefPtr<GdkCursor>> cursor(adoptGRef(gdk_cursor_new_from_name("default", nullptr)));
    return cursor;
}
#endif

static const char* cursorName(const Cursor& cursor)
{
    switch (cursor.type()) {
    case Cursor::Type::Pointer:
        return "default";
    case Cursor::Type::Cross:
        return "crosshair";
    case Cursor::Type::Hand:
        return "pointer";
    case Cursor::Type::IBeam:
        return "text";
    case Cursor::Type::Wait:
        return "wait";
    case Cursor::Type::Help:
        return "help";
    case Cursor::Type::Move:
    case Cursor::Type::MiddlePanning:
        return "move";
    case Cursor::Type::EastResize:
    case Cursor::Type::EastPanning:
        return "e-resize";
    case Cursor::Type::NorthResize:
    case Cursor::Type::NorthPanning:
        return "n-resize";
    case Cursor::Type::NorthEastResize:
    case Cursor::Type::NorthEastPanning:
        return "ne-resize";
    case Cursor::Type::NorthWestResize:
    case Cursor::Type::NorthWestPanning:
        return "nw-resize";
    case Cursor::Type::SouthResize:
    case Cursor::Type::SouthPanning:
        return "s-resize";
    case Cursor::Type::SouthEastResize:
    case Cursor::Type::SouthEastPanning:
        return "se-resize";
    case Cursor::Type::SouthWestResize:
    case Cursor::Type::SouthWestPanning:
        return "sw-resize";
    case Cursor::Type::WestResize:
    case Cursor::Type::WestPanning:
        return "w-resize";
    case Cursor::Type::NorthSouthResize:
        return "ns-resize";
    case Cursor::Type::EastWestResize:
        return "ew-resize";
    case Cursor::Type::NorthEastSouthWestResize:
        return "nesw-resize";
    case Cursor::Type::NorthWestSouthEastResize:
        return "nwse-resize";
    case Cursor::Type::ColumnResize:
        return "col-resize";
    case Cursor::Type::RowResize:
        return "row-resize";
    case Cursor::Type::VerticalText:
        return "vertical-text";
    case Cursor::Type::Cell:
        return "cell";
    case Cursor::Type::ContextMenu:
        return "context-menu";
    case Cursor::Type::Alias:
        return "alias";
    case Cursor::Type::Progress:
        return "progress";
    case Cursor::Type::NoDrop:
        return "no-drop";
    case Cursor::Type::NotAllowed:
        return "not-allowed";
    case Cursor::Type::Copy:
        return "copy";
    case Cursor::Type::None:
        return "none";
    case Cursor::Type::ZoomIn:
        return "zoom-in";
    case Cursor::Type::ZoomOut:
        return "zoom-out";
    case Cursor::Type::Grab:
        return "grab";
    case Cursor::Type::Grabbing:
        return "grabbing";
    case Cursor::Type::Custom:
        return nullptr;
    case Cursor::Type::Invalid:
        break;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

#if GTK_CHECK_VERSION(4, 22, 0)
struct SetCursorCallbackData {
    GRefPtr<GdkTexture> texture;
    IntPoint hotSpot;
    IntSize size;
};
WEBKIT_DEFINE_ASYNC_DATA_STRUCT(SetCursorCallbackData)
#endif

void webkitWebViewBaseSetCursor(WebKitWebViewBase* webViewBase, const Cursor& cursor)
{
    if (cursor.type() == Cursor::Type::Invalid)
        return;

    // [GTK] Widget::setCursor() gets called frequently
    // http://bugs.webkit.org/show_bug.cgi?id=16388
    // Setting the cursor may be an expensive operation in some backends,
    // so don't re-set the cursor if it's already set to the target value.

#if USE(GTK4)
    GdkCursor* currentCursor = gtk_widget_get_cursor(GTK_WIDGET(webViewBase));
#else
    GdkWindow* window = gtk_widget_get_window(GTK_WIDGET(webViewBase));
    GdkCursor* currentCursor = gdk_window_get_cursor(window);
#endif

    if (const char* name = cursorName(cursor)) {
#if USE(GTK4)
        if (currentCursor && !g_strcmp0(name, gdk_cursor_get_name(currentCursor)))
            return;
        GRefPtr<GdkCursor> newCursor = adoptGRef(gdk_cursor_new_from_name(name, fallbackCursor().get()));
        gtk_widget_set_cursor(GTK_WIDGET(webViewBase), newCursor.get());
#else
        if (!currentCursor && cursor.type() == Cursor::Type::Pointer)
            return;
        GRefPtr<GdkCursor> newCursor = adoptGRef(gdk_cursor_new_from_name(gtk_widget_get_display(GTK_WIDGET(webViewBase)), name));
        gdk_window_set_cursor(window, newCursor.get());
#endif
        return;
    }

    RefPtr nativeImage = cursor.image();
    if (!nativeImage)
        return;

    auto cursorScale = FloatSize { nativeImage->size() } / cursor.size();
    IntPoint effectiveHotSpot = cursor.hotSpot().scaled(1 / cursorScale.width(), 1 / cursorScale.height());
    auto platformImage = nativeImage->platformImage();

#if USE(GTK4)
    if (cursor.size() != FloatSize { nativeImage->size() }) {
        auto scaledSize = expandedIntSize(cursor.size());
#if GTK_CHECK_VERSION(4, 22, 0)
        auto texture = skiaImageToGdkTexture(*platformImage.get());
        if (!texture)
            return;

        auto* data = createSetCursorCallbackData();
        data->texture = WTF::move(texture);
        data->hotSpot = effectiveHotSpot;
        data->size = scaledSize;

        GRefPtr<GdkCursor> newCursor = adoptGRef(gdk_cursor_new_from_callback(+[](GdkCursor*, int, double, int* width, int* height, int* x, int* y, gpointer userData) -> GdkTexture* {
            auto* data = static_cast<SetCursorCallbackData*>(userData);
            *width = data->size.width();
            *height = data->size.height();
            *x = data->hotSpot.x();
            *y = data->hotSpot.y();
            return GDK_TEXTURE(g_object_ref(data->texture.get()));
        }, data, reinterpret_cast<GDestroyNotify>(destroySetCursorCallbackData), fallbackCursor().get()));
        gtk_widget_set_cursor(GTK_WIDGET(webViewBase), newCursor.get());
        return;
#else
        platformImage = SkiaUtilities::scaleImagePixels(platformImage, scaledSize);
        if (!platformImage)
            return;
#endif
    }

    auto texture = skiaImageToGdkTexture(*platformImage.get());
    if (!texture)
        return;

    GRefPtr<GdkCursor> newCursor = adoptGRef(gdk_cursor_new_from_texture(texture.get(), effectiveHotSpot.x(), effectiveHotSpot.y(), fallbackCursor().get()));
    gtk_widget_set_cursor(GTK_WIDGET(webViewBase), newCursor.get());
#else
    RefPtr surface = skiaImageToCairoSurface(*platformImage.get());
    if (!surface)
        return;

    cairo_surface_set_device_scale(surface.get(), cursorScale.width(), cursorScale.height());
    GRefPtr<GdkCursor> newCursor = adoptGRef(gdk_cursor_new_from_surface(gtk_widget_get_display(GTK_WIDGET(webViewBase)), surface.get(), effectiveHotSpot.x(), effectiveHotSpot.y()));
    gdk_window_set_cursor(window, newCursor.get());
#endif // USE(GTK4)
}
