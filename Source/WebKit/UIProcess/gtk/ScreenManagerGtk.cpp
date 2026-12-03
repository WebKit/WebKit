/*
 * Copyright (C) 2023 Igalia S.L.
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

#include "config.h"
#include "ScreenManager.h"

#include "GtkUtilities.h"
#include <WebCore/AnimationFrameRate.h>
#include <WebCore/PlatformScreen.h>

namespace WebKit {
using namespace WebCore;

static PlatformDisplayID generatePlatformDisplayID()
{
    static PlatformDisplayID id;
    return ++id;
}

Screen::Screen(GRefPtr<PlatformScreen>&& platformScreen)
    : m_screen(WTF::move(platformScreen))
    , m_id(generatePlatformDisplayID())
{
}

Screen::~Screen() = default;

FloatRect Screen::rect() const
{
    GdkRectangle geometry;
    gdk_monitor_get_geometry(m_screen.get(), &geometry);
    return FloatRect(geometry.x, geometry.y, geometry.width, geometry.height);
}

FloatRect Screen::availableRect() const
{
    GdkRectangle workArea;
    monitorWorkArea(m_screen.get(), &workArea);
    return FloatRect(workArea.x, workArea.y, workArea.width, workArea.height);
}

IntSize Screen::physicalSize() const
{
    return { gdk_monitor_get_width_mm(m_screen.get()), gdk_monitor_get_height_mm(m_screen.get()) };
}

#if !USE(GTK4)
static GdkVisual* systemVisual()
{
    if (auto* screen = gdk_display_get_default_screen(gdk_display_get_default()))
        return gdk_screen_get_system_visual(screen);
    return nullptr;
}
#endif

int Screen::depth() const
{
#if !USE(GTK4)
    if (auto* visual = systemVisual())
        return gdk_visual_get_depth(visual);
#endif
    return 24;
}

int Screen::depthPerComponent() const
{
#if !USE(GTK4)
    if (auto* visual = systemVisual()) {
        int redDepth;
        gdk_visual_get_red_pixel_details(visual, nullptr, nullptr, &redDepth);
        return redDepth;
    }
#endif
    return 8;
}

unsigned Screen::refreshRate() const
{
    if (auto rate = gdk_monitor_get_refresh_rate(m_screen.get()))
        return rate / 1000;
    return WebCore::FullSpeedFramesPerSecond;
}

UTF8CStringView Screen::connector() const
{
#if USE(GTK4)
    return UTF8CStringView::unsafeFromUTF8(gdk_monitor_get_connector(m_screen.get()));
#else
    if (!m_connector) {
        auto* display = gdk_monitor_get_display(m_screen.get());
        auto* gdkScreen = gdk_display_get_default_screen(display);
        if (!gdkScreen)
            return { };

        const int monitorCount = gdk_display_get_n_monitors(display);
        for (int i = 0; i < monitorCount; ++i) {
            if (gdk_display_get_monitor(display, i) != m_screen.get())
                continue;
            ALLOW_DEPRECATED_DECLARATIONS_BEGIN
            m_connector.reset(gdk_screen_get_monitor_plug_name(gdkScreen, i));
            ALLOW_DEPRECATED_DECLARATIONS_END
            break;
        }
    }

    return UTF8CStringView::unsafeFromUTF8(m_connector.get());
#endif
}

ScreenManager::ScreenManager()
{
    auto* display = gdk_display_get_default();
#if USE(GTK4)
    auto* monitors = gdk_display_get_monitors(display);
    auto monitorsCount = g_list_model_get_n_items(monitors);
    for (unsigned i = 0; i < monitorsCount; ++i) {
        GRefPtr monitor = adoptGRef(GDK_MONITOR(g_list_model_get_item(monitors, i)));
        m_screens.append(Screen::create(WTF::move(monitor)));
    }
    g_signal_connect(monitors, "items-changed", G_CALLBACK(+[](GListModel* monitors, guint index, guint removedCount, guint addedCount, ScreenManager* manager) {
        manager->m_screens.removeAt(index, removedCount);

        for (unsigned i = 0; i < addedCount; ++i) {
            GRefPtr monitor = adoptGRef(GDK_MONITOR(g_list_model_get_item(monitors, index + i)));
            manager->m_screens.insert(index + i, Screen::create(WTF::move(monitor)));
        }
        manager->propertiesDidChange();
    }), this);
#else
    auto monitorsCount = gdk_display_get_n_monitors(display);
    for (int i = 0; i < monitorsCount; ++i) {
        if (auto* monitor = gdk_display_get_monitor(display, i))
            addScreen(monitor);
    }
    g_signal_connect(display, "monitor-added", G_CALLBACK(+[](GdkDisplay*, GdkMonitor* monitor, ScreenManager* manager) {
        manager->addScreen(monitor);
        manager->propertiesDidChange();
    }), this);
    g_signal_connect(display, "monitor-removed", G_CALLBACK(+[](GdkDisplay*, GdkMonitor* monitor, ScreenManager* manager) {
        manager->removeScreen(monitor);
        manager->propertiesDidChange();
    }), this);
#endif
    updatePrimaryDisplayID();
}

void ScreenManager::updatePrimaryDisplayID()
{
    RefPtr<Screen> screen;
    auto* display = gdk_display_get_default();

#if USE(GTK4)
    // GTK4 doesn't have the concept of primary monitor, so we always use the first one.
    auto* monitors = gdk_display_get_monitors(display);
    if (!g_list_model_get_n_items(monitors)) {
        m_primaryDisplayID = 0;
        return;
    }

    auto monitor = adoptGRef(GDK_MONITOR(g_list_model_get_item(monitors, 0)));
    screen = this->screen(monitor.get());
#else
    auto* primaryMonitor = gdk_display_get_primary_monitor(display);
    if (!primaryMonitor) {
        if (gdk_display_get_n_monitors(display))
            primaryMonitor = gdk_display_get_monitor(display, 0);
    }
    screen = this->screen(primaryMonitor);
#endif

    m_primaryDisplayID = screen ? screen->id() : 0;
}

#if ENABLE(TOUCH_EVENTS)
bool ScreenManager::hasTouchDevice()
{
    if (auto* seat = gdk_display_get_default_seat(gdk_display_get_default()))
        return gdk_seat_get_capabilities(seat) & GDK_SEAT_CAPABILITY_TOUCH;
    return true;
}
#endif

} // namespace WebKit
