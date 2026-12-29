/*
 * Copyright (C) 2026 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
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
#include <wtf/glib/GLibExtras.h>

static GTestDBus* s_testBus;

class MediaSessionTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(MediaSessionTest);

    static void nameOwnerChangedCallback(GDBusConnection*, const char*, const char*, const char*, const char*, GVariant* parameters, MediaSessionTest* test)
    {
        const char* newOwner;
        g_variant_get(parameters, "(&s&s&s)", nullptr, nullptr, &newOwner);
        test->m_hasMprisPlayer = *newOwner;
        if (test->m_waitingForMprisPlayer)
            test->quitMainLoop();
    }

    MediaSessionTest()
        : m_bus(adoptGRef(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)))
    {
        m_nameOwnerChangedSignalID = g_dbus_connection_signal_subscribe(m_bus.get(), "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged", "/org/freedesktop/DBus",
            "org.mpris.MediaPlayer2", G_DBUS_SIGNAL_FLAGS_MATCH_ARG0_NAMESPACE, reinterpret_cast<GDBusSignalCallback>(nameOwnerChangedCallback), this, nullptr);
        g_assert_cmpuint(m_nameOwnerChangedSignalID, !=, 0);
    }

    ~MediaSessionTest()
    {
        g_dbus_connection_signal_unsubscribe(m_bus.get(), m_nameOwnerChangedSignalID);
    }

    void waitUntilHasMprisPlayer(bool hasMprisPlayer)
    {
        m_waitingForMprisPlayer = true;
        while (m_hasMprisPlayer != hasMprisPlayer)
            g_main_loop_run(m_mainLoop);
        m_waitingForMprisPlayer = false;
    }

    GRefPtr<GDBusConnection> m_bus;
    unsigned m_nameOwnerChangedSignalID { 0 };
    bool m_hasMprisPlayer { false };
    bool m_waitingForMprisPlayer { false };
};

static void testMediaSessionAudioEnded(MediaSessionTest* test, gconstpointer)
{
    // The web view must be realized for the audio to load.
    test->showInWindow();

    static const char html[] = "<html><head><title>Chat</title></head><body><script>window.sound = new Audio('silence.webm');</script></body></html>";
    auto resourcePath = gBuildFilename(Test::getResourcesDir(), "silence.webm");
    GUniquePtr<char> resourceURL(g_filename_to_uri(resourcePath.utf8(), nullptr, nullptr));
    test->loadHtml(html, resourceURL.get());
    test->waitUntilLoadFinished();

    static const char playUntilEnded[] = "await sound.play(); await new Promise(resolve => { sound.onended = resolve; }); sound.currentTime = 0; return true;";
    GUniqueOutPtr<GError> error;
    test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished(playUntilEnded, nullptr, nullptr, &error.outPtr());
    g_assert_no_error(error.get());
    test->waitUntilHasMprisPlayer(false);
    // Rewinding the ended sound, as web apps do, must not bring the player back.
    test->wait(0.5);
    g_assert_false(test->m_hasMprisPlayer);

    // Nor must loading another sound that doesn't play.
    test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("let other = new Audio('silence.webm'); await new Promise(resolve => { other.oncanplaythrough = resolve; }); return true;", nullptr, nullptr, &error.outPtr());
    g_assert_no_error(error.get());
    test->wait(0.5);
    g_assert_false(test->m_hasMprisPlayer);

    test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("await sound.play(); return true;", nullptr, nullptr, &error.outPtr());
    g_assert_no_error(error.get());
    test->waitUntilHasMprisPlayer(true);
}

void beforeAll()
{
    // Like layout tests, don't depend on an audio server.
    g_setenv("GST_PLUGIN_FEATURE_RANK", "fakeaudiosink:max", TRUE);

    s_testBus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(s_testBus);

    MediaSessionTest::add("WebKitWebView", "media-session-audio-ended", testMediaSessionAudioEnded);
}

void afterAll()
{
    g_test_dbus_down(s_testBus);
    g_clear_object(&s_testBus);
}
