/*
 * Copyright (C) 2026 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "WebViewTest.h"

#include <atomic>
#include <wtf/Threading.h>
#include <wtf/glib/WTFGType.h>

// At this rate a page renders at 36 fps in power saver mode, so it skips three updates in a row.
static constexpr unsigned refreshRate = 144;

G_DECLARE_FINAL_TYPE(TestSyncObserver, test_sync_observer, TEST, SYNC_OBSERVER, WPEScreenSyncObserver)
struct _TestSyncObserverPrivate {
};
WEBKIT_DEFINE_FINAL_TYPE(TestSyncObserver, test_sync_observer, WPE_TYPE_SCREEN_SYNC_OBSERVER, WPEScreenSyncObserver)

static void test_sync_observer_class_init(TestSyncObserverClass* observerClass)
{
    // The test calls sync() all the time, it does nothing when there are no callbacks.
    auto* syncObserverClass = WPE_SCREEN_SYNC_OBSERVER_CLASS(observerClass);
    syncObserverClass->start = [](WPEScreenSyncObserver*) { };
    syncObserverClass->stop = [](WPEScreenSyncObserver*) { };
}

G_DECLARE_FINAL_TYPE(TestScreen, test_screen, TEST, SCREEN, WPEScreen)
struct _TestScreenPrivate {
    GRefPtr<WPEScreenSyncObserver> syncObserver;
};
WEBKIT_DEFINE_FINAL_TYPE(TestScreen, test_screen, WPE_TYPE_SCREEN, WPEScreen)

static void test_screen_class_init(TestScreenClass* screenClass)
{
    WPE_SCREEN_CLASS(screenClass)->get_sync_observer = [](WPEScreen* screen) {
        auto& syncObserver = TEST_SCREEN(screen)->priv->syncObserver;
        if (!syncObserver)
            syncObserver = adoptGRef(WPE_SCREEN_SYNC_OBSERVER(g_object_new(test_sync_observer_get_type(), nullptr)));
        return syncObserver.get();
    };
}

G_DECLARE_FINAL_TYPE(TestToplevel, test_toplevel, TEST, TOPLEVEL, WPEToplevel)
struct _TestToplevelPrivate {
    GRefPtr<WPEScreen> screen;
};
WEBKIT_DEFINE_FINAL_TYPE(TestToplevel, test_toplevel, WPE_TYPE_TOPLEVEL, WPEToplevel)

static void test_toplevel_class_init(TestToplevelClass* toplevelClass)
{
    WPE_TOPLEVEL_CLASS(toplevelClass)->get_screen = [](WPEToplevel* toplevel) {
        return TEST_TOPLEVEL(toplevel)->priv->screen.get();
    };
}

class DisplayRefreshTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(DisplayRefreshTest);

    DisplayRefreshTest()
        : m_screen(adoptGRef(WPE_SCREEN(g_object_new(test_screen_get_type(), "id", 1, "width", 800, "height", 600, "refresh-rate", refreshRate * 1000, nullptr))))
    {
        wpe_display_screen_added(m_display.get(), m_screen.get());

        GRefPtr<WPEToplevel> toplevel = adoptGRef(WPE_TOPLEVEL(g_object_new(test_toplevel_get_type(), "display", m_display.get(), nullptr)));
        TEST_TOPLEVEL(toplevel.get())->priv->screen = m_screen;
        auto* view = webkit_web_view_get_wpe_view(m_webView.get());
        wpe_view_set_toplevel(view, toplevel.get());
        wpe_view_resized(view, 800, 600);
        wpe_view_map(view);

        m_syncThread = Thread::create("ScreenSync"_s, [this, observer = wpe_screen_get_sync_observer(m_screen.get())] {
            while (!m_isFinished) {
                sleep(1_s / refreshRate);
                WPE_SCREEN_SYNC_OBSERVER_GET_CLASS(observer)->sync(observer);
            }
        });
    }

    ~DisplayRefreshTest()
    {
        m_isFinished = true;
        m_syncThread->waitForCompletion();
    }

    void scrollDown()
    {
        auto* view = webkit_web_view_get_wpe_view(m_webView.get());
        auto* event = wpe_event_scroll_new(view, WPE_INPUT_SOURCE_MOUSE, 0, static_cast<WPEModifiers>(0), 0, -1, FALSE, FALSE, 10, 10);
        wpe_view_event(view, event);
        wpe_event_unref(event);
    }

    // Returns how long the page takes to render the frames in milliseconds, or 0 if it doesn't render them in 10 seconds.
    double renderFrames(unsigned count)
    {
        GUniquePtr<char> body(g_strdup_printf(
            "return new Promise(resolve => {"
            "    const start = performance.now();"
            "    let frames = 0;"
            "    function frame() {"
            "        if (++frames > %u)"
            "            resolve(performance.now() - start);"
            "        else"
            "            requestAnimationFrame(frame);"
            "    }"
            "    frame();"
            "    setTimeout(() => resolve(0), 10000);"
            "});", count));
        GUniqueOutPtr<GError> error;
        auto* result = runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished(body.get(), nullptr, nullptr, &error.outPtr());
        g_assert_no_error(error.get());
        return javascriptResultToNumber(result);
    }

private:
    GRefPtr<WPEScreen> m_screen;
    RefPtr<Thread> m_syncThread;
    std::atomic<bool> m_isFinished { false };
};

static void testDisplayRefreshScrollInPowerSaverMode(DisplayRefreshTest* test, gconstpointer)
{
    test->showInWindow();
    test->loadHtml("<body style='height: 5000px'></body>", nullptr);
    test->waitUntilLoadFinished();

    // The page gets the power profile asynchronously. 10 frames take 139 ms at 72 fps, and 278 ms at 36 fps.
    bool isInPowerSaverMode = false;
    for (unsigned i = 0; i < 20 && !isInPowerSaverMode; ++i)
        isInPowerSaverMode = test->renderFrames(10) > 200;
    g_assert_true(isInPowerSaverMode);

    test->scrollDown();
    g_assert_cmpfloat(test->renderFrames(50), >, 0);
    test->assertJavaScriptBecomesTrue("scrollY > 0");
}

static GTestDBus* s_bus;
static GRefPtr<GDBusConnection> s_connection;

// GPowerProfileMonitor gets the profile from this service.
static void startPowerProfilesService()
{
    s_bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(s_bus);
    const char* address = g_test_dbus_get_bus_address(s_bus);
    g_setenv("DBUS_SYSTEM_BUS_ADDRESS", address, TRUE);

    GUniqueOutPtr<GError> error;
    s_connection = adoptGRef(g_dbus_connection_new_for_address_sync(address,
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, &error.outPtr()));
    g_assert_no_error(error.get());

    static const char* introspectionXML =
        "<node><interface name='org.freedesktop.UPower.PowerProfiles'>"
        "<property name='ActiveProfile' type='s' access='read'/>"
        "</interface></node>";
    auto* nodeInfo = g_dbus_node_info_new_for_xml(introspectionXML, &error.outPtr());
    g_assert_no_error(error.get());

    static const GDBusInterfaceVTable vtable = {
        nullptr,
        [](GDBusConnection*, const char*, const char*, const char*, const char*, GError**, gpointer) {
            return g_variant_new_string("power-saver");
        },
        nullptr,
        { }
    };
    g_dbus_connection_register_object(s_connection.get(), "/org/freedesktop/UPower/PowerProfiles", nodeInfo->interfaces[0], &vtable, nullptr, nullptr, &error.outPtr());
    g_assert_no_error(error.get());
    g_dbus_node_info_unref(nodeInfo);

    g_bus_own_name_on_connection(s_connection.get(), "org.freedesktop.UPower.PowerProfiles", G_BUS_NAME_OWNER_FLAGS_NONE, nullptr, nullptr, nullptr, nullptr);
}

void beforeAll()
{
    // The legacy API doesn't have screens.
    if (Test::s_useWPELegacyAPI)
        return;

    startPowerProfilesService();
    DisplayRefreshTest::add("DisplayRefresh", "scroll-in-power-saver-mode", testDisplayRefreshScrollInPowerSaverMode);
}

void afterAll()
{
    if (!s_bus)
        return;

    g_dbus_connection_close_sync(s_connection.get(), nullptr, nullptr);
    s_connection = nullptr;
    g_test_dbus_down(s_bus);
    g_clear_object(&s_bus);
}
