/*
 * Copyright (C) 2011 Igalia S.L.
 * Copyright (C) 2014 Collabora Ltd.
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
#include "WebKitTestServer.h"
#include "WebViewTest.h"
#include <glib/gstdio.h>
#include <wtf/glib/GLibExtras.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GSpanExtras.h>

#if USE(GTK4)
#include <webkit/WebKitWebViewBaseInternal.h>
#endif

class IsPlayingAudioWebViewTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(IsPlayingAudioWebViewTest);

    static void isPlayingAudioChanged(GObject*, GParamSpec*, IsPlayingAudioWebViewTest* test)
    {
        g_signal_handlers_disconnect_by_func(test->webView(), reinterpret_cast<void*>(isPlayingAudioChanged), test);
        g_main_loop_quit(test->m_mainLoop);
    }

    void waitUntilIsPlayingAudioChanged()
    {
        g_signal_connect(m_webView.get(), "notify::is-playing-audio", G_CALLBACK(isPlayingAudioChanged), this);
        g_main_loop_run(m_mainLoop);
    }

    void periodicallyCheckIsPlayingForAWhile()
    {
        m_tickCount = 0;
        g_timeout_add(50, [](gpointer userData) -> gboolean {
            auto* test = static_cast<IsPlayingAudioWebViewTest*>(userData);
            g_assert_true(webkit_web_view_is_playing_audio(test->webView()));
            test->m_tickCount++;
            if (test->m_tickCount >= 10) {
                test->quitMainLoop();
                return G_SOURCE_REMOVE;
            }
            return G_SOURCE_CONTINUE;
        }, this);
        g_main_loop_run(m_mainLoop);
    }

private:
    uint32_t m_tickCount { 0 };
};

class HasProtectedMediaWebViewTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(HasProtectedMediaWebViewTest);

    static void hasProtectedMediaChanged(GObject*, GParamSpec*, HasProtectedMediaWebViewTest* test)
    {
        g_signal_handlers_disconnect_by_func(test->webView(), reinterpret_cast<void*>(hasProtectedMediaChanged), test);
        g_main_loop_quit(test->m_mainLoop);
    }

    void waitUntilHasProtectedMediaChanged()
    {
        g_signal_connect(m_webView.get(), "notify::has-protected-media", G_CALLBACK(hasProtectedMediaChanged), this);
        g_main_loop_run(m_mainLoop);
    }

    void periodicallyCheckHasProtectedMediaForAWhile()
    {
        m_tickCount = 0;
        g_timeout_add(50, [](gpointer userData) -> gboolean {
            auto* test = static_cast<HasProtectedMediaWebViewTest*>(userData);
            g_assert_true(webkit_web_view_has_protected_media(test->webView()));
            test->m_tickCount++;
            if (test->m_tickCount >= 10) {
                test->quitMainLoop();
                return G_SOURCE_REMOVE;
            }
            return G_SOURCE_CONTINUE;
        }, this);
        g_main_loop_run(m_mainLoop);
    }

private:
    uint32_t m_tickCount { 0 };
};


#if ENABLE(2022_GLIB_API) && ENABLE(APPLICATION_MANIFEST)
class ApplicationManifestWebViewTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(ApplicationManifestWebViewTest);

    WebKitApplicationManifest* getApplicationManifest(GCancellable* cancellable = nullptr)
    {
        m_manifest = nullptr;
        webkit_web_view_get_application_manifest(webView(), cancellable, [](GObject* object, GAsyncResult* result, gpointer userData) {
            auto* test = static_cast<ApplicationManifestWebViewTest*>(userData);
            test->m_manifest = adoptGRef(webkit_web_view_get_application_manifest_finish(WEBKIT_WEB_VIEW(object), result, &test->m_error.outPtr()));
            test->quitMainLoop();
        }, this);
        g_main_loop_run(m_mainLoop);
        return m_manifest.get();
    }

    const GError* error() const { return m_error.get(); }

private:
    GRefPtr<WebKitApplicationManifest> m_manifest;
    GUniqueOutPtr<GError> m_error;
};
#endif // ENABLE(2022_GLIB_API) && ENABLE(APPLICATION_MANIFEST)

static WebKitTestServer* gServer;

static void testWebViewWebContext(WebViewTest* test, gconstpointer)
{
    g_assert_true(webkit_web_view_get_context(test->webView()) == test->m_webContext.get());
    g_assert_true(webkit_web_context_get_default() != test->m_webContext.get());

    // Check that a web view created with g_object_new has the default context.
    auto webView = test->createWebView("web-context", nullptr, nullptr);
    g_assert_true(webkit_web_view_get_context(webView.get()) == webkit_web_context_get_default());

    // Check that a web view created with a related view has the related view context.
    webView = test->createWebView("related-view", test->webView(), nullptr);
    g_assert_true(webkit_web_view_get_context(webView.get()) == test->m_webContext.get());
}

static void testWebViewWebContextLifetime(WebViewTest* test, gconstpointer)
{
    WebKitWebContext* webContext = webkit_web_context_new();
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webContext));

    auto webView = test->createWebView("web-context", webContext, nullptr);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    g_object_unref(webContext);

    // Check that the web view still has a valid context.
    WebKitWebContext* tmpContext = webkit_web_view_get_context(WEBKIT_WEB_VIEW(webView.get()));
    g_assert_true(WEBKIT_IS_WEB_CONTEXT(tmpContext));
    webView = nullptr;

    WebKitWebContext* webContext2 = webkit_web_context_new();
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webContext2));

    auto webView2 = test->createWebView("web-context", webContext2, nullptr);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView2.get()));
    webView2 = nullptr;

    // Check that the context is still valid.
    g_assert_true(WEBKIT_IS_WEB_CONTEXT(webContext2));
    g_object_unref(webContext2);
}

#if ENABLE(2022_GLIB_API) && ENABLE(APPLICATION_MANIFEST)
static void testWebViewApplicationManifest(ApplicationManifestWebViewTest* test, gconstpointer)
{
    test->loadURI(gServer->getURIForPath("/application-manifest"));
    test->waitUntilLoadFinished();

    GRefPtr<WebKitApplicationManifest> manifestRef = test->getApplicationManifest();
    g_assert_no_error(test->error());
    auto* manifest = manifestRef.get();
    g_assert_nonnull(manifest);
    g_assert_cmpstr(webkit_application_manifest_get_name(manifest), ==, "WebKit PWA");
    g_assert_cmpstr(webkit_application_manifest_get_short_name(manifest), ==, "PWA");
    g_assert_cmpstr(webkit_application_manifest_get_description(manifest), ==, "An application manifest test.");
    ASSERT_CMP_CSTRING(webkit_application_manifest_get_start_uri(manifest), ==, gServer->getURIForPath("/application/"));
    ASSERT_CMP_CSTRING(webkit_application_manifest_get_scope(manifest), ==, gServer->getURIForPath("/application/"));
    g_assert_cmpstr(webkit_application_manifest_get_display_mode(manifest), ==, "standalone");

#if PLATFORM(GTK)
    using ManifestColor = GdkRGBA;
#elif PLATFORM(WPE)
    using ManifestColor = WebKitColor;
#endif
    const ManifestColor* color = webkit_application_manifest_get_background_color(manifest);
    g_assert_nonnull(color);
    g_assert_cmpfloat(color->red, ==, 1);
    g_assert_cmpfloat(color->green, ==, 0);
    g_assert_cmpfloat(color->blue, ==, 0);
    g_assert_cmpfloat(color->alpha, ==, 1);
    color = webkit_application_manifest_get_background_color_dark(manifest);
    g_assert_nonnull(color);
    g_assert_cmpfloat(color->red, ==, 0);
    g_assert_cmpfloat(color->green, ==, 1);
    g_assert_cmpfloat(color->blue, ==, 0);
    g_assert_cmpfloat(color->alpha, ==, 1);
    color = webkit_application_manifest_get_theme_color(manifest);
    g_assert_nonnull(color);
    g_assert_cmpfloat(color->red, ==, 0);
    g_assert_cmpfloat(color->green, ==, 0);
    g_assert_cmpfloat(color->blue, ==, 1);
    g_assert_cmpfloat(color->alpha, ==, 1);
    color = webkit_application_manifest_get_theme_color_dark(manifest);
    g_assert_null(color);

    auto* fullManifest = webkit_application_manifest_get_full_manifest(manifest);
    g_assert_true(g_variant_is_of_type(fullManifest, G_VARIANT_TYPE_VARDICT));
    g_assert_true(fullManifest == webkit_application_manifest_get_full_manifest(manifest));
    const char* arbitraryString = nullptr;
    g_assert_true(g_variant_lookup(fullManifest, "arbitrary_string", "&s", &arbitraryString));
    g_assert_cmpstr(arbitraryString, ==, "value");
    gboolean arbitraryBoolean = FALSE;
    g_assert_true(g_variant_lookup(fullManifest, "arbitrary_boolean", "b", &arbitraryBoolean));
    g_assert_true(arbitraryBoolean);
    double arbitraryInteger = 0;
    g_assert_true(g_variant_lookup(fullManifest, "arbitrary_integer", "d", &arbitraryInteger));
    g_assert_cmpfloat(arbitraryInteger, ==, 42);
    double arbitraryNumber = 0;
    g_assert_true(g_variant_lookup(fullManifest, "arbitrary_number", "d", &arbitraryNumber));
    g_assert_cmpfloat(arbitraryNumber, ==, 2.5);
    GRefPtr<GVariant> arbitraryNull = adoptGRef(g_variant_lookup_value(fullManifest, "arbitrary_null", G_VARIANT_TYPE("mv")));
    g_assert_nonnull(arbitraryNull);
    g_assert_cmpuint(g_variant_n_children(arbitraryNull.get()), ==, 0);
    GRefPtr<GVariant> arbitraryObject = adoptGRef(g_variant_lookup_value(fullManifest, "arbitrary_object", G_VARIANT_TYPE_VARDICT));
    g_assert_nonnull(arbitraryObject);
    const char* nestedValue = nullptr;
    g_assert_true(g_variant_lookup(arbitraryObject.get(), "nested", "&s", &nestedValue));
    g_assert_cmpstr(nestedValue, ==, "value");
    GRefPtr<GVariant> arbitraryArray = adoptGRef(g_variant_lookup_value(fullManifest, "arbitrary_array", G_VARIANT_TYPE("av")));
    g_assert_nonnull(arbitraryArray);
    g_assert_cmpuint(g_variant_n_children(arbitraryArray.get()), ==, 3);
    GRefPtr<GVariant> arrayItem = adoptGRef(g_variant_get_child_value(arbitraryArray.get(), 1));
    GRefPtr<GVariant> arrayValue = adoptGRef(g_variant_get_variant(arrayItem.get()));
    g_assert_cmpstr(g_variant_get_string(arrayValue.get(), nullptr), ==, "two");

    auto* shortcuts = webkit_application_manifest_get_shortcuts(manifest);
    g_assert_nonnull(shortcuts);
    auto* shortcut = shortcuts[0];
    g_assert_true(WEBKIT_IS_APPLICATION_MANIFEST_SHORTCUT(shortcut));
    g_assert_cmpstr(webkit_application_manifest_shortcut_get_name(shortcut), ==, "Compose");
    ASSERT_CMP_CSTRING(webkit_application_manifest_shortcut_get_uri(shortcut), ==, gServer->getURIForPath("/application/compose"));
    auto* shortcutIcons = webkit_application_manifest_shortcut_get_icons(shortcut);
    g_assert_nonnull(shortcutIcons);
    auto* shortcutIcon = shortcutIcons[0];
    g_assert_true(WEBKIT_IS_APPLICATION_MANIFEST_ICON(shortcutIcon));
    g_assert_null(shortcutIcons[1]);
    ASSERT_CMP_CSTRING(webkit_application_manifest_icon_get_uri(shortcutIcon), ==, gServer->getURIForPath("/shortcut-icon.png"));
    auto* shortcutIconSizes = webkit_application_manifest_icon_get_sizes(shortcutIcon);
    g_assert_cmpstr(shortcutIconSizes[0], ==, "32x32");
    g_assert_null(shortcutIconSizes[1]);
    g_assert_cmpstr(webkit_application_manifest_icon_get_mime_type(shortcutIcon), ==, "image/png");
    g_assert_false(webkit_application_manifest_icon_get_is_maskable(shortcutIcon));
    g_assert_true(webkit_application_manifest_icon_get_is_monochrome(shortcutIcon));
    g_assert_true(G_IS_LOADABLE_ICON(shortcutIcon));

    auto* shortcutWithoutIcons = shortcuts[1];
    g_assert_true(WEBKIT_IS_APPLICATION_MANIFEST_SHORTCUT(shortcutWithoutIcons));
    g_assert_cmpstr(webkit_application_manifest_shortcut_get_name(shortcutWithoutIcons), ==, "Settings");
    ASSERT_CMP_CSTRING(webkit_application_manifest_shortcut_get_uri(shortcutWithoutIcons), ==, gServer->getURIForPath("/settings"));
    g_assert_null(webkit_application_manifest_shortcut_get_icons(shortcutWithoutIcons)[0]);
    g_assert_null(shortcuts[2]);

    auto* icons = webkit_application_manifest_get_icons(manifest);
    g_assert_nonnull(icons);
    auto* icon = icons[0];
    g_assert_true(WEBKIT_IS_APPLICATION_MANIFEST_ICON(icon));
    g_assert_null(icons[1]);
    ASSERT_CMP_CSTRING(webkit_application_manifest_icon_get_uri(icon), ==, gServer->getURIForPath("/icon.png"));
    auto* sizes = webkit_application_manifest_icon_get_sizes(icon);
    g_assert_cmpstr(sizes[0], ==, "48x48");
    g_assert_cmpstr(sizes[1], ==, "96x96");
    g_assert_null(sizes[2]);
    g_assert_cmpstr(webkit_application_manifest_icon_get_mime_type(icon), ==, "image/png");
    g_assert_true(webkit_application_manifest_icon_get_is_maskable(icon));
    g_assert_false(webkit_application_manifest_icon_get_is_monochrome(icon));
    g_assert_true(G_IS_LOADABLE_ICON(icon));

    GUniqueOutPtr<gchar> MIMEType;
    GUniqueOutPtr<GError> error;
    GRefPtr<GInputStream> stream = adoptGRef(g_loadable_icon_load(G_LOADABLE_ICON(icon), 0, &MIMEType.outPtr(), nullptr, &error.outPtr()));
    g_assert_no_error(error.get());
    g_assert_nonnull(stream);
    g_assert_cmpstr(MIMEType.get(), ==, "image/png");
    g_autoptr(GBytes) iconData = g_input_stream_read_bytes(stream.get(), 1, nullptr, &error.outPtr());
    g_assert_no_error(error.get());
    g_assert_cmpuint(g_bytes_get_size(iconData), ==, 1);

    GRefPtr<GCancellable> cancellable = adoptGRef(g_cancellable_new());
    g_cancellable_cancel(cancellable.get());
    g_assert_null(test->getApplicationManifest(cancellable.get()));
    g_assert_error(test->error(), G_IO_ERROR, G_IO_ERROR_CANCELLED);

    test->loadURI(gServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    g_assert_null(test->getApplicationManifest());
    g_assert_no_error(test->error());
}
#endif // ENABLE(2022_GLIB_API) && ENABLE(APPLICATION_MANIFEST)

static void testWebViewCloseQuickly(WebViewTest* test, gconstpointer)
{
    auto webView = test->createWebView();
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    g_idle_add([](gpointer userData) -> gboolean {
        static_cast<WebViewTest*>(userData)->quitMainLoop();
        return G_SOURCE_REMOVE;
    }, test);
    g_main_loop_run(test->m_mainLoop);
    webView = nullptr;
}

#if PLATFORM(WPE)
#if USE(LIBWPE)
static void testWebViewWebBackend(Test* test, gconstpointer)
{
#if ENABLE(WPE_PLATFORM)
    if (test->m_display) {
        g_test_skip(nullptr);
        return;
    }
#endif
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    static struct wpe_view_backend_interface s_testingInterface = {
        // create
        [](void*, struct wpe_view_backend*) -> void* { return nullptr; },
        // destroy
        [](void*) { },
        // initialize
        [](void*) { },
        // get_renderer_host_fd
        [](void*) -> int { return -1; },
        // padding
        nullptr,
        nullptr,
        nullptr,
        nullptr
    };

    // User provided backend with default deleter (we don't have a way to check the backend will be actually freed).
    GRefPtr<WebKitWebView> webView = adoptGRef(webkit_web_view_new(webkit_web_view_backend_new(wpe_view_backend_create_with_backend_interface(&s_testingInterface, nullptr), nullptr, nullptr)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    auto* viewBackend = webkit_web_view_get_backend(webView.get());
    g_assert_nonnull(viewBackend);
    auto* wpeBackend = webkit_web_view_backend_get_wpe_backend(viewBackend);
    g_assert_nonnull(wpeBackend);
    webView = nullptr;

    // User provided backend with destroy notify.
    wpeBackend = wpe_view_backend_create_with_backend_interface(&s_testingInterface, nullptr);
    webView = adoptGRef(webkit_web_view_new(webkit_web_view_backend_new(wpeBackend, [](gpointer userData) {
        auto* backend = *static_cast<struct wpe_view_backend**>(userData);
        wpe_view_backend_destroy(backend);
        *static_cast<struct wpe_view_backend**>(userData) = nullptr;
    }, &wpeBackend)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    webView = nullptr;
    g_assert_null(wpeBackend);

    // User provided backend owned by another object with destroy notify.
    static bool hasInstance = false;
    struct BackendOwner {
        BackendOwner(struct wpe_view_backend* backend)
            : backend(backend)
        {
            hasInstance = true;
        }

        ~BackendOwner()
        {
            wpe_view_backend_destroy(backend);
            hasInstance = false;
        }

        struct wpe_view_backend* backend;
    };
    auto* owner = new BackendOwner(wpe_view_backend_create_with_backend_interface(&s_testingInterface, nullptr));
    g_assert_true(hasInstance);
    webView = adoptGRef(webkit_web_view_new(webkit_web_view_backend_new(owner->backend, [](gpointer userData) {
        delete static_cast<BackendOwner*>(userData);
    }, owner)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    g_assert_true(hasInstance);
    webView = nullptr;
    g_assert_false(hasInstance);
    ALLOW_DEPRECATED_DECLARATIONS_END
}
#endif // USE(LIBWPE)

#if ENABLE(WPE_PLATFORM)
static void testWebViewDisplay(WebViewTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip(nullptr);
        return;
    }

    // Tests are created with a headless display.
    auto* display = webkit_web_view_get_display(test->webView());
    g_assert_true(WPE_IS_DISPLAY_HEADLESS(display));

    // A web view created without a display uses the default one (mock display for the tests).
    GRefPtr<WebKitWebView> webView = adoptGRef(WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, nullptr)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    display = webkit_web_view_get_display(webView.get());
    g_assert_true(WPE_IS_DISPLAY(display));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(display), ==, "WPEDisplayMock");
    g_assert_true(display == wpe_display_get_default());
}

static void testWebViewWPEView(WebViewTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip(nullptr);
        return;
    }

    // Tests are created with a headless display.
    auto* view = webkit_web_view_get_wpe_view(test->webView());
    g_assert_true(WPE_IS_VIEW_HEADLESS(view));
    g_assert_true(wpe_view_get_display(view) == test->m_display.get());

    // A web view created without a display uses the default one (mock display for the tests).
    GRefPtr<WebKitWebView> webView = adoptGRef(WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, nullptr)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    view = webkit_web_view_get_wpe_view(webView.get());
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(view));
    g_assert_true(WPE_IS_VIEW(view));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(view), ==, "WPEViewMock");
    g_assert_true(wpe_view_get_display(view) == wpe_display_get_default());
}
#endif
#endif // PLATFORM(WPE)

static void ephemeralViewloadChanged(WebKitWebView* webView, WebKitLoadEvent loadEvent, WebViewTest* test)
{
    if (loadEvent != WEBKIT_LOAD_FINISHED)
        return;
    g_signal_handlers_disconnect_by_func(webView, reinterpret_cast<void*>(ephemeralViewloadChanged), test);
    test->quitMainLoop();
}

static void testWebViewEphemeral(WebViewTest* test, gconstpointer)
{
#if ENABLE(2022_GLIB_API)
    auto* networkSession = webkit_web_view_get_network_session(test->webView());
    g_assert_false(webkit_network_session_is_ephemeral(networkSession));
    auto* manager = webkit_network_session_get_website_data_manager(networkSession);
    g_assert_false(webkit_website_data_manager_is_ephemeral(manager));
    GRefPtr<WebKitNetworkSession> ephemeralSession = adoptGRef(webkit_network_session_new_ephemeral());
#else
    g_assert_false(webkit_web_view_is_ephemeral(test->webView()));
    g_assert_false(webkit_web_context_is_ephemeral(webkit_web_view_get_context(test->webView())));
    auto* manager = webkit_web_context_get_website_data_manager(test->m_webContext.get());
    g_assert_false(webkit_website_data_manager_is_ephemeral(manager));
    g_assert_true(webkit_web_view_get_website_data_manager(test->webView()) == manager);
#endif
    webkit_website_data_manager_clear(manager, WEBKIT_WEBSITE_DATA_DISK_CACHE, 0, nullptr, [](GObject* manager, GAsyncResult* result, gpointer userData) {
        webkit_website_data_manager_clear_finish(WEBKIT_WEBSITE_DATA_MANAGER(manager), result, nullptr);
        static_cast<WebViewTest*>(userData)->quitMainLoop();
    }, test);
    g_main_loop_run(test->m_mainLoop);

    // A WebView on a non ephemeral context can be ephemeral.
    auto webView = test->createWebView(
#if ENABLE(2022_GLIB_API)
        "network-session", ephemeralSession.get(),
#else
        "is-ephemeral", TRUE,
#endif
        nullptr);
#if ENABLE(2022_GLIB_API)
    g_assert_true(webkit_network_session_is_ephemeral(webkit_web_view_get_network_session(webView.get())));
    g_assert_true(webkit_web_view_get_network_session(webView.get()) != networkSession);
#else
    g_assert_true(webkit_web_view_is_ephemeral(webView.get()));
    g_assert_false(webkit_web_context_is_ephemeral(webkit_web_view_get_context(webView.get())));
    g_assert_true(webkit_web_view_get_website_data_manager(webView.get()) != manager);
#endif

    g_signal_connect(webView.get(), "load-changed", G_CALLBACK(ephemeralViewloadChanged), test);
    webkit_web_view_load_uri(webView.get(), gServer->getURIForPath("/").legacyCStringPointer());
    g_main_loop_run(test->m_mainLoop);

    // Disk cache delays the storing of initial resources for 1 second to avoid
    // affecting early page load. So, wait 1 second here to make sure resources
    // have already been stored.
    test->wait(1);

    webkit_website_data_manager_fetch(manager, WEBKIT_WEBSITE_DATA_DISK_CACHE, nullptr, [](GObject* manager, GAsyncResult* result, gpointer userData) {
        auto* test = static_cast<WebViewTest*>(userData);
        g_assert_null(webkit_website_data_manager_fetch_finish(WEBKIT_WEBSITE_DATA_MANAGER(manager), result, nullptr));
        test->quitMainLoop();
    }, test);
    g_main_loop_run(test->m_mainLoop);
}

static void testWebViewCustomCharset(WebViewTest* test, gconstpointer)
{
    test->loadURI(gServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    g_assert_null(webkit_web_view_get_custom_charset(test->webView()));
    webkit_web_view_set_custom_charset(test->webView(), "utf8");
    // Changing the charset reloads the page, so wait until reloaded.
    test->waitUntilLoadFinished();
    g_assert_cmpstr(webkit_web_view_get_custom_charset(test->webView()), ==, "utf8");

    // Go back to the default charset and wait until reloaded.
    webkit_web_view_set_custom_charset(test->webView(), nullptr);
    test->waitUntilLoadFinished();
    g_assert_null(webkit_web_view_get_custom_charset(test->webView()));
}

static void testWebViewSettings(WebViewTest* test, gconstpointer)
{
    WebKitSettings* defaultSettings = webkit_web_view_get_settings(test->webView());
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(defaultSettings));
    g_assert_nonnull(defaultSettings);
    g_assert_true(webkit_settings_get_enable_javascript(defaultSettings));

    GRefPtr<WebKitSettings> newSettings = adoptGRef(webkit_settings_new());
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(newSettings.get()));
    g_object_set(G_OBJECT(newSettings.get()), "enable-javascript", FALSE, NULL);
    webkit_web_view_set_settings(test->webView(), newSettings.get());

    WebKitSettings* settings = webkit_web_view_get_settings(test->webView());
    g_assert_true(settings != defaultSettings);
    g_assert_false(webkit_settings_get_enable_javascript(settings));

    auto webView2 = test->createWebView();
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView2.get()));
    webkit_web_view_set_settings(WEBKIT_WEB_VIEW(webView2.get()), settings);
    g_assert_true(webkit_web_view_get_settings(WEBKIT_WEB_VIEW(webView2.get())) == settings);

    GRefPtr<WebKitSettings> newSettings2 = adoptGRef(webkit_settings_new());
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(newSettings2.get()));
    webkit_web_view_set_settings(WEBKIT_WEB_VIEW(webView2.get()), newSettings2.get());
    settings = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(webView2.get()));
    g_assert_true(settings == newSettings2.get());
    g_assert_true(webkit_settings_get_enable_javascript(settings));

    auto webView3 = test->createWebView("settings", newSettings2.get(), nullptr);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView3.get()));
    g_assert_true(webkit_web_view_get_settings(WEBKIT_WEB_VIEW(webView3.get())) == newSettings2.get());
}

static void testWebViewZoomLevel(WebViewTest* test, gconstpointer)
{
    g_assert_cmpfloat(webkit_web_view_get_zoom_level(test->webView()), ==, 1);
    webkit_web_view_set_zoom_level(test->webView(), 2.5);
    g_assert_cmpfloat(webkit_web_view_get_zoom_level(test->webView()), ==, 2.5);

    webkit_settings_set_zoom_text_only(webkit_web_view_get_settings(test->webView()), TRUE);
    // The zoom level shouldn't change when zoom-text-only setting changes.
    g_assert_cmpfloat(webkit_web_view_get_zoom_level(test->webView()), ==, 2.5);
}

static void magnificationChangedCallback(WebKitWebView*, GParamSpec*, bool* magnificationChanged)
{
    *magnificationChanged = true;
}

static void testWebViewMagnification(WebViewTest* test, gconstpointer)
{
    g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), ==, 1.0);

    bool magnificationChanged = false;
    gulong handlerId = g_signal_connect(test->webView(), "notify::magnification", G_CALLBACK(magnificationChangedCallback), &magnificationChanged);

    webkit_web_view_set_magnification(test->webView(), 2.5);
    g_assert_true(magnificationChanged);
    g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), ==, 2.5);
    g_signal_handler_disconnect(test->webView(), handlerId);

    // Magnification change should be independent of zoom level.
    g_assert_cmpfloat(webkit_web_view_get_zoom_level(test->webView()), ==, 1.0);

    // Zoom level change should be independent of magnification level.
    webkit_web_view_set_zoom_level(test->webView(), 1.5);
    g_assert_cmpfloat(webkit_web_view_get_zoom_level(test->webView()), ==, 1.5);
    g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), ==, 2.5);

    // Revert magnification back to 1.0, zoom level should remain 1.5.
    webkit_web_view_set_magnification(test->webView(), 1.0);
    g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), ==, 1.0);
    g_assert_cmpfloat(webkit_web_view_get_zoom_level(test->webView()), ==, 1.5);
}

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
static void waitForRenderingUpdate(WebViewTest* test)
{
    GUniqueOutPtr<GError> error;
    test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(() => setTimeout(() => resolve(1), 100))));", nullptr, nullptr, &error.outPtr());
    g_assert_no_error(error.get());
}

static void loadPinchZoomPage(WebViewTest* test, const char* touchAction)
{
    GUniquePtr<char> html(g_strdup_printf("<html><body style='margin:0; touch-action:%s'><div style='width:3000px; height:3000px'></div>"
        "<script>window.touchMoves = 0; window.addEventListener('touchmove', () => { window.touchMoves++; }, { passive: true });</script></body></html>", touchAction));
    test->showInWindow();
    test->loadHtml(html.get(), nullptr);
    test->waitUntilLoadFinished();

    // The touch actions and the event listeners are known to the scrolling thread once the page has been rendered.
    waitForRenderingUpdate(test);
}

static double evaluateNumber(WebViewTest* test, const char* script)
{
    GUniqueOutPtr<GError> error;
    JSCValue* value = test->runJavaScriptAndWaitUntilFinished(script, &error.outPtr());
    g_assert_no_error(error.get());
    return WebViewTest::javascriptResultToNumber(value);
}

static void pinchToDoubleSize(WebViewTest* test)
{
    test->touchEvent(WPE_EVENT_TOUCH_DOWN, 1, 200, 200);
    test->touchEvent(WPE_EVENT_TOUCH_DOWN, 2, 300, 200);

    // The scale is relative to the distance when the fingers exceed the drag threshold, 120. Move back and forth around
    // the same center, waiting for the page each time, since the zoom begins once the web process has sent its geometry.
    test->touchEvent(WPE_EVENT_TOUCH_MOVE, 1, 180, 200);
    for (double offset : { 60, 80, 100, 120 }) {
        test->touchEvent(WPE_EVENT_TOUCH_MOVE, 1, 240 - offset, 200);
        test->touchEvent(WPE_EVENT_TOUCH_MOVE, 2, 240 + offset, 200);
        evaluateNumber(test, "window.touchMoves");
        test->wait(0.1);
    }

    test->touchEvent(WPE_EVENT_TOUCH_UP, 1, 120, 200);
    test->touchEvent(WPE_EVENT_TOUCH_UP, 2, 360, 200);
}

static void testWebViewPinchZoom(WebViewTest* test, gconstpointer)
{
    loadPinchZoomPage(test, "auto");
    g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), ==, 1);

    bool magnificationChanged = false;
    gulong handlerId = g_signal_connect(test->webView(), "notify::magnification", G_CALLBACK(magnificationChangedCallback), &magnificationChanged);
    pinchToDoubleSize(test);
    while (!magnificationChanged)
        test->wait(0.01);
    g_signal_handler_disconnect(test->webView(), handlerId);
    g_assert_cmpfloat_with_epsilon(webkit_web_view_get_magnification(test->webView()), 2, 0.0001);

    // The content between the fingers, at 240x200, stays there.
    g_assert_cmpfloat_with_epsilon(evaluateNumber(test, "window.scrollX"), 120, 15);
    g_assert_cmpfloat_with_epsilon(evaluateNumber(test, "window.scrollY"), 100, 2);
}

static void testWebViewPinchZoomTouchAction(WebViewTest* test, gconstpointer)
{
    loadPinchZoomPage(test, "pan-x pan-y");
    pinchToDoubleSize(test);
    g_assert_cmpfloat(evaluateNumber(test, "window.touchMoves"), >, 0);
    test->wait(0.2);
    g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), ==, 1);
}

static void testWebViewPinchZoomFrames(WebViewTest* test, gconstpointer)
{
    // Every cell has its own color.
    test->showInWindow();
    test->loadHtml("<html><body style='margin:0'><canvas width='3000' height='3000' style='display:block'></canvas><script>"
        "let context = document.querySelector('canvas').getContext('2d');"
        "for (let x = 0; x < 30; x++) { for (let y = 0; y < 30; y++) { context.fillStyle = `rgb(${x * 8}, ${y * 8}, 128)`; context.fillRect(x * 100, y * 100, 100, 100); } }"
        "window.scrollTo(1010, 1050);</script></body></html>", nullptr);
    test->waitUntilLoadFinished();
    waitForRenderingUpdate(test);

    // The content between the fingers, the center of the cell at 1200x1200, must stay there in every frame.
    struct Frames {
        unsigned count { 0 };
        unsigned misplaced { 0 };
    } frames;
    auto* view = webkit_web_view_get_wpe_view(test->webView());
    gulong handlerId = g_signal_connect(view, "buffer-rendered", G_CALLBACK(+[](WPEView*, WPEBuffer* buffer, gpointer userData) {
        GUniqueOutPtr<GError> error;
        GBytes* pixels = wpe_buffer_import_to_pixels(buffer, &error.outPtr());
        g_assert_no_error(error.get());
        auto data = span(pixels);
        size_t offset = 200 * (data.size() / wpe_buffer_get_height(buffer)) + 240 * 4;
        auto& frames = *static_cast<Frames*>(userData);
        frames.count++;
        // The format is BGRA.
        if (std::abs(data[offset + 2] - 12 * 8) > 3 || std::abs(data[offset + 1] - 12 * 8) > 3) {
            frames.misplaced++;
            g_test_message("Frame %u shows the cell %gx%g", frames.count, data[offset + 2] / 8., data[offset + 1] / 8.);
        }
    }), &frames);

    auto pinch = [&](std::initializer_list<double> offsets) {
        double first = *offsets.begin();
        test->touchEvent(WPE_EVENT_TOUCH_DOWN, 1, 240 - first, 200);
        test->touchEvent(WPE_EVENT_TOUCH_DOWN, 2, 240 + first, 200);
        double last = first;
        for (double offset : offsets) {
            test->touchEvent(WPE_EVENT_TOUCH_MOVE, 1, 240 - offset, 200);
            test->touchEvent(WPE_EVENT_TOUCH_MOVE, 2, 240 + offset, 200);
            if (offset != std::data(offsets)[offsets.size() - 1])
                test->wait(0.03);
            last = offset;
        }
        test->touchEvent(WPE_EVENT_TOUCH_UP, 1, 240 - last, 200);
        test->touchEvent(WPE_EVENT_TOUCH_UP, 2, 240 + last, 200);
        test->wait(0.2);
    };
    for (unsigned i = 0; i < 3; ++i) {
        pinch({ 50, 56, 60, 70, 80, 90, 100, 110 });
        g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), >, 1.5);
        pinch({ 110, 104, 100, 90, 80, 75, 70 });
    }
    g_signal_handler_disconnect(view, handlerId);

    g_assert_cmpuint(frames.count, >, 0);
    g_assert_cmpuint(frames.misplaced, ==, 0);
}

static void testWebViewTwoFingerScroll(WebViewTest* test, gconstpointer)
{
    for (const char* touchAction : { "auto", "pan-x pan-y" }) {
        loadPinchZoomPage(test, touchAction);
        test->touchEvent(WPE_EVENT_TOUCH_DOWN, 1, 200, 400);
        test->touchEvent(WPE_EVENT_TOUCH_DOWN, 2, 300, 400);
        for (double y = 390; y >= 200; y -= 10) {
            test->touchEvent(WPE_EVENT_TOUCH_MOVE, 1, 200, y);
            test->touchEvent(WPE_EVENT_TOUCH_MOVE, 2, 300, y);
        }
        test->touchEvent(WPE_EVENT_TOUCH_UP, 1, 200, 200);
        test->touchEvent(WPE_EVENT_TOUCH_UP, 2, 300, 200);
        test->assertJavaScriptBecomesTrue("window.scrollY >= 200");
        g_assert_cmpfloat(evaluateNumber(test, "window.scrollX"), ==, 0);
        g_assert_cmpfloat(webkit_web_view_get_magnification(test->webView()), ==, 1);
    }
}

static void testWebViewDoubleTap(WebViewTest* test, gconstpointer)
{
    test->loadHtml("<html><body><div style='width:500px; height:500px'></div><script>window.clicks = 0; window.doubleClicks = 0;"
        "document.addEventListener('click', () => { window.clicks++; }); document.addEventListener('dblclick', () => { window.doubleClicks++; });</script></body></html>", nullptr);
    test->waitUntilLoadFinished();
    test->showInWindow();

    auto tapAt = [&](double x, double y, unsigned time) {
        test->touchEvent(WPE_EVENT_TOUCH_DOWN, 1, x, y, time);
        test->touchEvent(WPE_EVENT_TOUCH_UP, 1, x, y, time ? time + 50 : 0);
    };
    auto tap = [&](unsigned time) {
        tapAt(100, 100, time);
    };

    // Taps farther apart than the double click time are single clicks.
    tap(1000);
    tap(2000);
    test->assertJavaScriptBecomesTrue("window.clicks === 2");
    g_assert_cmpfloat(evaluateNumber(test, "window.doubleClicks"), ==, 0);

    tap(3000);
    tap(3200);
    test->assertJavaScriptBecomesTrue("window.clicks === 4 && window.doubleClicks === 1");

    // A finger doesn't hit the same point twice.
    tapAt(100, 100, 4000);
    tapAt(110, 108, 4200);
    test->assertJavaScriptBecomesTrue("window.clicks === 6 && window.doubleClicks === 2");

    // Quick taps on different places are single clicks.
    tapAt(100, 100, 5000);
    tapAt(300, 300, 5200);
    tapAt(100, 100, 5400);
    test->assertJavaScriptBecomesTrue("window.clicks === 9");
    g_assert_cmpfloat(evaluateNumber(test, "window.doubleClicks"), ==, 2);

    // Taps without a time can't be told to be quick.
    tap(0);
    tap(0);
    test->assertJavaScriptBecomesTrue("window.clicks === 11");
    g_assert_cmpfloat(evaluateNumber(test, "window.doubleClicks"), ==, 2);
}
#endif

static void testWebViewRunAsyncFunctions(WebViewTest* test, gconstpointer)
{
    GUniqueOutPtr<GError> error;

    JSCValue* value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise((resolve) => { resolve(42); });", nullptr, nullptr, &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 42);

    GVariantDict dict;
    g_variant_dict_init(&dict, nullptr);
    g_variant_dict_insert(&dict, "count", "u", 42);
    auto* args = g_variant_dict_end(&dict);
    g_variant_ref(args);
    value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise((resolve) => { resolve(count); });", args, nullptr, &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 42);
    g_assert_false(g_variant_is_floating(args));
    g_variant_unref(args);

    g_variant_dict_init(&dict, nullptr);
    g_variant_dict_insert(&dict, "motto", "s", "Never gonna give you up");
    args = g_variant_dict_end(&dict);
    value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise((resolve) => { resolve(motto); });", args, nullptr, &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    GUniquePtr<char> valueString(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "Never gonna give you up");

    value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise(function(resolve, reject) { setTimeout(function(){ reject('Rejected!') }, 0); })", nullptr, nullptr, &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);
    g_assert_true(g_strstr_len(error->message, strlen(error->message), "Rejected!") != nullptr);

    g_variant_dict_init(&dict, nullptr);
    g_variant_dict_insert(&dict, "countt", "u", 42);
    args = g_variant_dict_end(&dict);
    value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise((resolve) => { resolve(count); });", args, nullptr, &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);

    g_variant_dict_init(&dict, nullptr);
    g_variant_dict_insert(&dict, "count", "u", 42);
    args = g_variant_dict_end(&dict);
    value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return count", args, nullptr, &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 42);

    g_variant_dict_init(&dict, nullptr);
    g_variant_dict_insert(&dict, "count", "(u)", 42);
    args = g_variant_dict_end(&dict);
    g_variant_ref(args);
    value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise((resolve) => { resolve(count); });", args, nullptr, &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_INVALID_PARAMETER);
    g_assert_false(g_variant_is_floating(args));
    g_variant_unref(args);

    {
        // Set a value in main world.
        JSCValue* value = test->runJavaScriptAndWaitUntilFinished("a = 25;", &error.outPtr());
        g_assert_nonnull(value);
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
        g_assert_no_error(error.get());
        g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 25);

        // Read back value from main world.
        value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return a", nullptr, nullptr, &error.outPtr());
        g_assert_nonnull(value);
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
        g_assert_no_error(error.get());
        g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 25);

        // Values of the main world are not available in the isolated one.
        value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return a", nullptr, "WebExtensionTestScriptWorld", &error.outPtr());
        g_assert_null(value);
        g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);

        // An empty string for world name is a distinct isolated world.
        value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return a", nullptr, "", &error.outPtr());
        g_assert_null(value);
        g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);

        // Running a script in a world that doesn't exist should fail.
        value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return a", nullptr, "InvalidScriptWorld", &error.outPtr());
        g_assert_null(value);
        g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);
    }

    {
        // Disable JS support and expect an error when attempting to evaluate JS code.
        WebKitSettings* defaultSettings = webkit_web_view_get_settings(test->webView());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(defaultSettings));
        g_assert_nonnull(defaultSettings);
        g_assert_true(webkit_settings_get_enable_javascript(defaultSettings));

        GRefPtr<WebKitSettings> newSettings = adoptGRef(webkit_settings_new());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(newSettings.get()));
        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript", FALSE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());

        JSCValue* value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise((resolve) => { resolve(42); });", nullptr, nullptr, &error.outPtr());
        g_assert_null(value);
        g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);

        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript", TRUE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());
    }

    {
        // Disable JS markup support and expect no error when attempting to evaluate JS code.
        WebKitSettings* defaultSettings = webkit_web_view_get_settings(test->webView());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(defaultSettings));
        g_assert_nonnull(defaultSettings);
        g_assert_true(webkit_settings_get_enable_javascript_markup(defaultSettings));

        GRefPtr<WebKitSettings> newSettings = adoptGRef(webkit_settings_new());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(newSettings.get()));
        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript-markup", FALSE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());

        JSCValue* value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished("return new Promise((resolve) => { resolve(42); });", nullptr, nullptr, &error.outPtr());
        g_assert_nonnull(value);
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
        g_assert_no_error(error.get());

        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript-markup", TRUE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());
    }
}

static void testWebViewRunJavaScript(WebViewTest* test, gconstpointer)
{
    static const char* html = "<html><body><a id='WebKitLink' href='http://www.webkitgtk.org/' title='WebKitGTK Title'>WebKitGTK Website</a></body></html>";
    test->loadHtml(html, "file:///");
    test->waitUntilLoadFinished();

    GUniqueOutPtr<GError> error;
    JSCValue* value = test->runJavaScriptAndWaitUntilFinished("window.document.getElementById('WebKitLink').title;", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    GUniquePtr<char> valueString(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "WebKitGTK Title");

    value = test->runJavaScriptAndWaitUntilFinished("window.document.getElementById('WebKitLink').href;", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    valueString.reset(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "http://www.webkitgtk.org/");

    value = test->runJavaScriptAndWaitUntilFinished("window.document.getElementById('WebKitLink').textContent", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    valueString.reset(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "WebKitGTK Website");

    value = test->runJavaScriptAndWaitUntilFinished("a = 25;", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 25);

    value = test->runJavaScriptAndWaitUntilFinished("a = 2.5;", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 2.5);

    value = test->runJavaScriptAndWaitUntilFinished("a = true", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));

    value = test->runJavaScriptAndWaitUntilFinished("a = false", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_false(WebViewTest::javascriptResultToBoolean(value));

    value = test->runJavaScriptAndWaitUntilFinished("a = null", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultIsNull(value));

    value = test->runJavaScriptAndWaitUntilFinished("function Foo() { a = 25; } Foo();", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultIsUndefined(value));

    GUniquePtr<char> scriptFile(g_build_filename(WEBKIT_SRC_DIR, "Tools", "TestWebKitAPI", "Tests", "JavaScriptCore", "glib", "script.js", nullptr));
    GUniqueOutPtr<char> contents;
    gsize contentsSize;
    g_assert_true(g_file_get_contents(scriptFile.get(), &contents.outPtr(), &contentsSize, nullptr));
    value = test->runJavaScriptAndWaitUntilFinished(contents.get(), contentsSize, &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    value = test->runJavaScriptAndWaitUntilFinished("testStringWithNull()", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_true(JSC_IS_VALUE(value));
    g_assert_no_error(error.get());
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_true(jsc_value_is_string(value));
    valueString.reset(jsc_value_to_string(value));
    g_assert_cmpstr(valueString.get(), ==, "String");
    GRefPtr<GBytes> valueBytes = adoptGRef(jsc_value_to_string_as_bytes(value));
    GString* expected = g_string_new("String");
    expected = g_string_append_c(expected, '\0');
    expected = g_string_append(expected, "With");
    expected = g_string_append_c(expected, '\0');
    expected = g_string_append(expected, "Null");
    GRefPtr<GBytes> expectedBytes = adoptGRef(g_string_free_to_bytes(expected));
    g_assert_true(g_bytes_equal(valueBytes.get(), expectedBytes.get()));

    value = test->runJavaScriptFromGResourceAndWaitUntilFinished("/org/webkit/glib/tests/link-title.js", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    valueString.reset(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "WebKitGTK Title");

    value = test->runJavaScriptFromGResourceAndWaitUntilFinished("/wrong/path/to/resource.js", &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), G_RESOURCE_ERROR, G_RESOURCE_ERROR_NOT_FOUND);

    value = test->runJavaScriptAndWaitUntilFinished("foo();", &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);
    g_assert_true(g_str_has_prefix(error->message, "file:///"));

    value = test->runJavaScriptAndWaitUntilFinished("window.document.body", &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_INVALID_RESULT);

    // Values of the main world are not available in the isolated one.
    value = test->runJavaScriptInWorldAndWaitUntilFinished("a", "WebExtensionTestScriptWorld", nullptr, &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);
    g_assert_true(g_str_has_prefix(error->message, "file:///"));

    value = test->runJavaScriptInWorldAndWaitUntilFinished("a = 50", "WebExtensionTestScriptWorld", nullptr, &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 50);

    // Values of the isolated world are not available in the normal one.
    value = test->runJavaScriptAndWaitUntilFinished("a", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 25);

    // Running a script in a world that doesn't exist should fail.
    value = test->runJavaScriptInWorldAndWaitUntilFinished("a", "InvalidScriptWorld", "foo:///bar", &error.outPtr());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);
    g_assert_true(g_str_has_prefix(error->message, "foo:///bar"));

    {
        // Disable JS support and expect an error when attempting to evaluate JS code.
        WebKitSettings* defaultSettings = webkit_web_view_get_settings(test->webView());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(defaultSettings));
        g_assert_nonnull(defaultSettings);
        g_assert_true(webkit_settings_get_enable_javascript(defaultSettings));

        GRefPtr<WebKitSettings> newSettings = adoptGRef(webkit_settings_new());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(newSettings.get()));
        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript", FALSE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());

        JSCValue* value = test->runJavaScriptAndWaitUntilFinished("console.log(\"Hi\");", &error.outPtr());
        g_assert_null(value);
        g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);

        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript", TRUE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());
    }

    {
        // Disable JS markup support and expect no error when attempting to evaluate JS code.
        WebKitSettings* defaultSettings = webkit_web_view_get_settings(test->webView());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(defaultSettings));
        g_assert_nonnull(defaultSettings);
        g_assert_true(webkit_settings_get_enable_javascript_markup(defaultSettings));

        GRefPtr<WebKitSettings> newSettings = adoptGRef(webkit_settings_new());
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(newSettings.get()));
        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript-markup", FALSE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());

        JSCValue* value = test->runJavaScriptAndWaitUntilFinished("console.log(\"Hi\");", &error.outPtr());
        g_assert_nonnull(value);
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
        g_assert_no_error(error.get());

        g_object_set(G_OBJECT(newSettings.get()), "enable-javascript-markup", TRUE, NULL);
        webkit_web_view_set_settings(test->webView(), newSettings.get());
    }
}

static void testWebViewRunJavaScriptWithoutUserGesture(WebViewTest* test, gconstpointer)
{
    test->loadHtml("<html><body></body></html>", "file:///");
    test->waitUntilLoadFinished();

    // Without a user gesture, the script has no transient activation, and the page gets no sticky activation.
    GUniqueOutPtr<GError> error;
    JSCValue* value = test->runJavaScriptWithoutUserGestureAndWaitUntilFinished("navigator.userActivation.isActive", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_false(WebViewTest::javascriptResultToBoolean(value));

    value = test->runAsyncJavaScriptFunctionWithoutUserGestureAndWaitUntilFinished("return navigator.userActivation.isActive;", nullptr, nullptr, &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_false(WebViewTest::javascriptResultToBoolean(value));

    value = test->runAsyncJavaScriptFunctionWithoutUserGestureAndWaitUntilFinished("return navigator.userActivation.isActive;", nullptr, "WebExtensionTestScriptWorld", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_false(WebViewTest::javascriptResultToBoolean(value));

    value = test->runJavaScriptWithoutUserGestureAndWaitUntilFinished("navigator.userActivation.hasBeenActive", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_false(WebViewTest::javascriptResultToBoolean(value));

    // With a user gesture, the script has transient activation, and the page keeps sticky activation.
    value = test->runJavaScriptAndWaitUntilFinished("navigator.userActivation.isActive", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));

    value = test->runJavaScriptWithoutUserGestureAndWaitUntilFinished("navigator.userActivation.hasBeenActive", &error.outPtr());
    g_assert_nonnull(value);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(value));
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));
}

class FullScreenClientTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(FullScreenClientTest);

    enum FullScreenEvent {
        None,
        Enter,
        Leave
    };

    static gboolean viewEnterFullScreenCallback(WebKitWebView*, FullScreenClientTest* test)
    {
        test->m_event = Enter;
        g_main_loop_quit(test->m_mainLoop);
        return FALSE;
    }

    static gboolean viewLeaveFullScreenCallback(WebKitWebView*, FullScreenClientTest* test)
    {
        test->m_event = Leave;
        g_main_loop_quit(test->m_mainLoop);
        return FALSE;
    }

    FullScreenClientTest()
        : m_event(None)
    {
        webkit_settings_set_enable_fullscreen(webkit_web_view_get_settings(m_webView.get()), TRUE);
        g_signal_connect(m_webView.get(), "enter-fullscreen", G_CALLBACK(viewEnterFullScreenCallback), this);
        g_signal_connect(m_webView.get(), "leave-fullscreen", G_CALLBACK(viewLeaveFullScreenCallback), this);
    }

    ~FullScreenClientTest()
    {
        g_signal_handlers_disconnect_matched(m_webView.get(), G_SIGNAL_MATCH_DATA, 0, 0, 0, 0, this);
    }

    void requestFullScreenAndWaitUntilEnteredFullScreen()
    {
        m_event = None;
        runJavaScriptAndWait("document.documentElement.webkitRequestFullScreen();");
    }

    static gboolean leaveFullScreenIdle(FullScreenClientTest* test)
    {
#if PLATFORM(GTK)
        test->keyStroke(GDK_KEY_Escape);
#else
        test->keyStroke(WPE_KEY_Escape);
#endif
        return FALSE;
    }

    void leaveFullScreenAndWaitUntilLeftFullScreen()
    {
        m_event = None;
        g_idle_add(reinterpret_cast<GSourceFunc>(leaveFullScreenIdle), this);
        g_main_loop_run(m_mainLoop);
    }

    FullScreenEvent m_event;
};

#if ENABLE(FULLSCREEN_API)
static void testWebViewFullScreen(FullScreenClientTest* test, gconstpointer)
{
    test->showInWindow();
    test->loadHtml("<html><body>FullScreen test</body></html>", 0);
    test->waitUntilLoadFinished();
    test->requestFullScreenAndWaitUntilEnteredFullScreen();
    g_assert_cmpint(test->m_event, ==, FullScreenClientTest::Enter);
    test->leaveFullScreenAndWaitUntilLeftFullScreen();
    g_assert_cmpint(test->m_event, ==, FullScreenClientTest::Leave);
}

static void testWebViewFullScreenWebProcessTerminated(FullScreenClientTest* test, gconstpointer)
{
#if ENABLE(WPE_PLATFORM)
    if (Test::s_useWPELegacyAPI) {
        g_test_skip("Leaving fullscreen when the web process ends is not implemented for the legacy API");
        return;
    }
#endif

    test->showInWindow();
    test->loadHtml("<html><body>FullScreen test</body></html>", nullptr);
    test->waitUntilLoadFinished();
    test->requestFullScreenAndWaitUntilEnteredFullScreen();
    g_assert_cmpint(test->m_event, ==, FullScreenClientTest::Enter);

    // The view leaves fullscreen when the web process ends.
    test->m_event = FullScreenClientTest::None;
    test->m_expectedWebProcessCrash = true;
    webkit_web_view_terminate_web_process(test->webView());
    g_assert_cmpint(test->m_event, ==, FullScreenClientTest::Leave);

    // A page loaded in a new web process can go fullscreen again.
    test->loadHtml("<html><body>FullScreen test</body></html>", nullptr);
    test->waitUntilLoadFinished();
    test->requestFullScreenAndWaitUntilEnteredFullScreen();
    g_assert_cmpint(test->m_event, ==, FullScreenClientTest::Enter);
    test->leaveFullScreenAndWaitUntilLeftFullScreen();
    g_assert_cmpint(test->m_event, ==, FullScreenClientTest::Leave);
}
#endif

static void testWebViewCanShowMIMEType(WebViewTest* test, gconstpointer)
{
    // Supported MIME types.
    g_assert_true(webkit_web_view_can_show_mime_type(test->webView(), "text/html"));
    g_assert_true(webkit_web_view_can_show_mime_type(test->webView(), "text/plain"));
    g_assert_true(webkit_web_view_can_show_mime_type(test->webView(), "image/jpeg"));

    // Unsupported MIME types.
    g_assert_false(webkit_web_view_can_show_mime_type(test->webView(), "text/vcard"));
    g_assert_false(webkit_web_view_can_show_mime_type(test->webView(), "application/zip"));
    g_assert_false(webkit_web_view_can_show_mime_type(test->webView(), "application/octet-stream"));
}

#if PLATFORM(GTK)
class FormClientTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(FormClientTest);

    static void submitFormCallback(WebKitWebView*, WebKitFormSubmissionRequest* request, FormClientTest* test)
    {
        test->submitForm(request);
    }

    FormClientTest()
        : m_submitPositionX(0)
        , m_submitPositionY(0)
    {
        g_signal_connect(m_webView.get(), "submit-form", G_CALLBACK(submitFormCallback), this);
    }

    ~FormClientTest()
    {
        g_signal_handlers_disconnect_matched(m_webView.get(), G_SIGNAL_MATCH_DATA, 0, 0, 0, 0, this);
    }

    void submitForm(WebKitFormSubmissionRequest* request)
    {
        assertObjectIsDeletedWhenTestFinishes(G_OBJECT(request));
        m_request = request;
        webkit_form_submission_request_submit(request);
        quitMainLoop();
    }

#if !USE(GTK4)
    GHashTable* getTextFieldsAsHashTable()
    {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
        return webkit_form_submission_request_get_text_fields(m_request.get());
#pragma GCC diagnostic pop
    }
#endif

    GPtrArray* getTextFieldNames()
    {
        GPtrArray* names;
        webkit_form_submission_request_list_text_fields(m_request.get(), &names, nullptr);
        return names;
    }

    GPtrArray* getTextFieldValues()
    {
        GPtrArray* values;
        webkit_form_submission_request_list_text_fields(m_request.get(), nullptr, &values);
        return values;
    }

    static gboolean doClickIdleCallback(FormClientTest* test)
    {
        test->clickMouseButton(test->m_submitPositionX, test->m_submitPositionY);
        return FALSE;
    }

    void submitFormAtPosition(int x, int y)
    {
        m_submitPositionX = x;
        m_submitPositionY = y;
        g_idle_add(reinterpret_cast<GSourceFunc>(doClickIdleCallback), this);
        g_main_loop_run(m_mainLoop);
    }

    int m_submitPositionX;
    int m_submitPositionY;
    GRefPtr<WebKitFormSubmissionRequest> m_request;
};

static void testWebViewSubmitForm(FormClientTest* test, gconstpointer)
{
    test->showInWindow();

    const char* formHTML =
        "<html><body>"
        " <form action='#'>"
        "  <input type='text' name='text1' value='value1'>"
        "  <input type='text' name='text2' value='value2'>"
        "  <input type='text' value='value3'>"
        "  <input type='text' name='text2'>"
        "  <input type='password' name='password' value='secret'>"
        "  <textarea cols='5' rows='5' name='textarea'>Text</textarea>"
        "  <input type='hidden' name='hidden1' value='hidden1'>"
        "  <input type='submit' value='Submit' style='position:absolute; left:1; top:1' size='10'>"
        " </form>"
        "</body></html>";

    test->loadHtml(formHTML, "file:///");
    test->waitUntilLoadFinished();
    test->submitFormAtPosition(5, 5);

#if !USE(GTK4)
    GHashTable* tableValues = test->getTextFieldsAsHashTable();
    g_assert_nonnull(tableValues);
    g_assert_cmpuint(g_hash_table_size(tableValues), ==, 4);
    g_assert_cmpstr(static_cast<char*>(g_hash_table_lookup(tableValues, "text1")), ==, "value1");
    g_assert_cmpstr(static_cast<char*>(g_hash_table_lookup(tableValues, "")), ==, "value3");
    g_assert_cmpstr(static_cast<char*>(g_hash_table_lookup(tableValues, "text2")), ==, "");
    g_assert_cmpstr(static_cast<char*>(g_hash_table_lookup(tableValues, "password")), ==, "secret");
#endif

    GPtrArray* names = test->getTextFieldNames();
    g_assert_nonnull(names);
    g_assert_cmpuint(names->len, ==, 5);
    g_assert_cmpstr(static_cast<char*>(names->pdata[0]), ==, "text1");
    g_assert_cmpstr(static_cast<char*>(names->pdata[1]), ==, "text2");
    g_assert_cmpstr(static_cast<char*>(names->pdata[2]), ==, "");
    g_assert_cmpstr(static_cast<char*>(names->pdata[3]), ==, "text2");
    g_assert_cmpstr(static_cast<char*>(names->pdata[4]), ==, "password");

    GPtrArray* values = test->getTextFieldValues();
    g_assert_nonnull(values);
    g_assert_cmpuint(values->len, ==, 5);
    g_assert_cmpstr(static_cast<char*>(values->pdata[0]), ==, "value1");
    g_assert_cmpstr(static_cast<char*>(values->pdata[1]), ==, "value2");
    g_assert_cmpstr(static_cast<char*>(values->pdata[2]), ==, "value3");
    g_assert_cmpstr(static_cast<char*>(values->pdata[3]), ==, "");
    g_assert_cmpstr(static_cast<char*>(values->pdata[4]), ==, "secret");
}
#endif // PLATFORM(GTK)

class SaveWebViewTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(SaveWebViewTest);

    SaveWebViewTest()
        : m_tempDirectory(g_dir_make_tmp("WebKit2SaveViewTest-XXXXXX", 0))
    {
    }

    ~SaveWebViewTest()
    {
        if (G_IS_FILE(m_file.get()))
            g_file_delete(m_file.get(), 0, 0);

        if (G_IS_INPUT_STREAM(m_inputStream.get()))
            g_input_stream_close(m_inputStream.get(), 0, 0);

        if (m_tempDirectory)
            g_rmdir(m_tempDirectory.get());
    }

    static void webViewSavedToStreamCallback(GObject* object, GAsyncResult* result, SaveWebViewTest* test)
    {
        GUniqueOutPtr<GError> error;
        test->m_inputStream = adoptGRef(webkit_web_view_save_finish(test->webView(), result, &error.outPtr()));
        g_assert_true(G_IS_INPUT_STREAM(test->m_inputStream.get()));
        g_assert_no_error(error.get());

        test->quitMainLoop();
    }

    static void webViewSavedToFileCallback(GObject* object, GAsyncResult* result, SaveWebViewTest* test)
    {
        GUniqueOutPtr<GError> error;
        g_assert_true(webkit_web_view_save_to_file_finish(test->webView(), result, &error.outPtr()));
        g_assert_no_error(error.get());

        test->quitMainLoop();
    }

    void saveAndWaitForStream()
    {
        webkit_web_view_save(m_webView.get(), WEBKIT_SAVE_MODE_MHTML, 0, reinterpret_cast<GAsyncReadyCallback>(webViewSavedToStreamCallback), this);
        g_main_loop_run(m_mainLoop);
    }

    void saveAndWaitForFile()
    {
        m_saveDestinationFilePath.reset(g_build_filename(m_tempDirectory.get(), "testWebViewSaveResult.mht", NULL));
        m_file = adoptGRef(g_file_new_for_path(m_saveDestinationFilePath.get()));
        webkit_web_view_save_to_file(m_webView.get(), m_file.get(), WEBKIT_SAVE_MODE_MHTML, 0, reinterpret_cast<GAsyncReadyCallback>(webViewSavedToFileCallback), this);
        g_main_loop_run(m_mainLoop);
    }

    GUniquePtr<char> m_tempDirectory;
    GUniquePtr<char> m_saveDestinationFilePath;
    GRefPtr<GInputStream> m_inputStream;
    GRefPtr<GFile> m_file;
};

static void testWebViewSave(SaveWebViewTest* test, gconstpointer)
{
    test->loadHtml("<html>"
        "<body>"
        "  <p>A paragraph with plain text</p>"
        "  <p>"
        "    A red box: <img src='data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAACXBIWXMAAAsTAAALEwEAmpwYAAAAB3RJTUUH3AYWDTMVwnSZnwAAAB1pVFh0Q29tbWVudAAAAAAAQ3JlYXRlZCB3aXRoIEdJTVBkLmUHAAAAFklEQVQI12P8z8DAwMDAxMDAwMDAAAANHQEDK+mmyAAAAABJRU5ErkJggg=='></br>"
        "    A blue box: <img src='data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAACXBIWXMAAAsTAAALEwEAmpwYAAAAB3RJTUUH3AYWDTMvBHhALQAAAB1pVFh0Q29tbWVudAAAAAAAQ3JlYXRlZCB3aXRoIEdJTVBkLmUHAAAAFklEQVQI12Nk4PnPwMDAxMDAwMDAAAALrwEPPIs1pgAAAABJRU5ErkJggg=='>"
        "  </p>"
        "</body>"
        "</html>", 0);
    test->waitUntilLoadFinished();

    // Write to a file and to an input stream.
    test->saveAndWaitForFile();
    test->saveAndWaitForStream();

    // We should have exactly the same amount of bytes in the file
    // than those coming from the GInputStream. We don't compare the
    // strings read since the 'Date' field and the boundaries will be
    // different on each case. MHTML functionality will be tested by
    // Layout tests, so checking the amount of bytes is enough.
    GUniqueOutPtr<GError> error;
    gchar buffer[512] = { 0 };
    gssize readBytes = 0;
    gssize totalBytesFromStream = 0;
    while ((readBytes = g_input_stream_read(test->m_inputStream.get(), &buffer, 512, 0, &error.outPtr()))) {
        g_assert_no_error(error.get());
        totalBytesFromStream += readBytes;
    }

    // Check that the file exists and that it contains the same amount of bytes.
    GRefPtr<GFileInfo> fileInfo = adoptGRef(g_file_query_info(test->m_file.get(), G_FILE_ATTRIBUTE_STANDARD_SIZE, static_cast<GFileQueryInfoFlags>(0), 0, 0));
    g_assert_cmpint(g_file_info_get_size(fileInfo.get()), ==, totalBytesFromStream);
}

// To test page visibility API. Currently only 'visible', 'hidden' and 'prerender' states are implemented fully in WebCore.
// See also http://www.w3.org/TR/2011/WD-page-visibility-20110602/ and https://developers.google.com/chrome/whitepapers/pagevisibility
static void testWebViewPageVisibility(WebViewTest* test, gconstpointer)
{
    test->loadHtml("<html><title></title>"
        "<body><p>Test Web Page Visibility</p>"
        "<script>"
        "document.addEventListener(\"visibilitychange\", onVisibilityChange, false);"
        "function onVisibilityChange() {"
        "    document.title = document.visibilityState;"
        "}"
        "</script>"
        "</body></html>",
        0);

    // Wait until the page is loaded. Initial visibility should be 'prerender'.
    test->waitUntilLoadFinished();

    GUniqueOutPtr<GError> error;
    JSCValue* value = test->runJavaScriptAndWaitUntilFinished("document.visibilityState;", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    GUniquePtr<char> valueString(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "hidden");

    value = test->runJavaScriptAndWaitUntilFinished("document.hidden;", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));

    // Show the page. The visibility should be updated to 'visible'.
    test->showInWindow();
    test->waitUntilTitleChangedTo("visible");

    value = test->runJavaScriptAndWaitUntilFinished("document.visibilityState;", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    valueString.reset(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "visible");

    value = test->runJavaScriptAndWaitUntilFinished("document.hidden;", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    g_assert_false(WebViewTest::javascriptResultToBoolean(value));

    // Hide the page. The visibility should be updated to 'hidden'.
    test->hideView();
    test->waitUntilTitleChangedTo("hidden");

    value = test->runJavaScriptAndWaitUntilFinished("document.visibilityState;", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    valueString.reset(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(valueString.get(), ==, "hidden");

    value = test->runJavaScriptAndWaitUntilFinished("document.hidden;", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));
}

static void testWebViewDocumentFocus(WebViewTest* test, gconstpointer)
{
    if (!g_strcmp0(g_getenv("UNDER_XVFB"), "yes")) {
        g_test_skip("This tests doesn't work under Xvfb");
        return;
    }

    test->showInWindow();
    test->loadHtml("<html><title></title>"
        "<body onload='document.getElementById(\"editable\").focus()'>"
        "<input id='editable'></input>"
        "<script>"
        "document.addEventListener(\"visibilitychange\", onVisibilityChange, false);"
        "function onVisibilityChange() {"
        "    document.title = document.visibilityState;"
        "}"
        "</script>"
        "</body></html>",
        nullptr);
    test->waitUntilLoadFinished();

    GUniqueOutPtr<GError> error;
    JSCValue* value = test->runJavaScriptAndWaitUntilFinished("document.hasFocus();", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));

    // Hide the view to make it lose the focus, the window is still the active one though.
    test->hideView();
    test->waitUntilTitleChangedTo("hidden");
    value = test->runJavaScriptAndWaitUntilFinished("document.hasFocus();", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    g_assert_false(WebViewTest::javascriptResultToBoolean(value));
}

static bool waitForAnimationFrames(WebViewTest* test)
{
    // Two frames, so that the composition of the rendering update that ran the first callback is done
    // when this returns. The timeout keeps the test from hanging when rendering updates no longer run.
    GUniqueOutPtr<GError> error;
    JSCValue* value = test->runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished(
        "return await Promise.race(["
        "    new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(() => resolve(true)))),"
        "    new Promise(resolve => setTimeout(() => resolve(false), 2000))"
        "]);", nullptr, nullptr, &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    return WebViewTest::javascriptResultToBoolean(value);
}

static void testWebViewRenderingAfterEmptySize(WebViewTest* test, gconstpointer)
{
    test->showInWindow(800, 600);
    test->loadHtml("<html><body><p>Rendering after the view had no height</p></body></html>", nullptr);
    test->waitUntilLoadFinished();
    g_assert_true(waitForAnimationFrames(test));

    // Give the view no height, then its height back. Rendering updates must run again.
    test->resizeView(800, 0);
    test->wait(0.2);
    test->resizeView(800, 600);
    g_assert_true(waitForAnimationFrames(test));
}

#if PLATFORM(GTK) || ENABLE(2022_GLIB_API)
class SnapshotWebViewTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(SnapshotWebViewTest);

#if PLATFORM(GTK) && !USE(GTK4)
    ~SnapshotWebViewTest()
    {
        if (m_snapshot)
            cairo_surface_destroy(m_snapshot);
    }
#endif

    static void onSnapshotReady(WebKitWebView* webView, GAsyncResult* result, SnapshotWebViewTest* test)
    {
        GUniqueOutPtr<GError> error;
#if USE(GTK4) || !PLATFORM(GTK)
        test->m_snapshot = adoptGRef(webkit_web_view_get_snapshot_finish(webView, result, &error.outPtr()));
#else
        test->m_snapshot = webkit_web_view_get_snapshot_finish(webView, result, &error.outPtr());
#endif
        g_assert_true(!test->m_snapshot || !error.get());
        if (error)
            g_assert_error(error.get(), WEBKIT_SNAPSHOT_ERROR, WEBKIT_SNAPSHOT_ERROR_FAILED_TO_CREATE);
        test->quitMainLoop();
    }

#if USE(GTK4)
    GdkTexture* getSnapshotAndWaitUntilReady(WebKitSnapshotRegion region, WebKitSnapshotOptions options)
#elif PLATFORM(GTK)
    cairo_surface_t* getSnapshotAndWaitUntilReady(WebKitSnapshotRegion region, WebKitSnapshotOptions options)
#else
    GRefPtr<WebKitImage> getSnapshotAndWaitUntilReady(WebKitSnapshotRegion region, WebKitSnapshotOptions options)
#endif
    {
#if PLATFORM(GTK) && !USE(GTK4)
        if (m_snapshot)
            cairo_surface_destroy(m_snapshot);
#endif
        m_snapshot = nullptr;
        webkit_web_view_get_snapshot(m_webView.get(), region, options, nullptr, reinterpret_cast<GAsyncReadyCallback>(onSnapshotReady), this);
        g_main_loop_run(m_mainLoop);
#if USE(GTK4)
        return m_snapshot.get();
#else
        return m_snapshot;
#endif
    }

    static void onSnapshotCancelledReady(WebKitWebView* webView, GAsyncResult* result, SnapshotWebViewTest* test)
    {
        GUniqueOutPtr<GError> error;
#if USE(GTK4) || !PLATFORM(GTK)
        test->m_snapshot = adoptGRef(webkit_web_view_get_snapshot_finish(webView, result, &error.outPtr()));
#else
        test->m_snapshot = webkit_web_view_get_snapshot_finish(webView, result, &error.outPtr());
#endif
        g_assert_null(test->m_snapshot);
        g_assert_error(error.get(), G_IO_ERROR, G_IO_ERROR_CANCELLED);
        test->quitMainLoop();
    }

    gboolean getSnapshotAndCancel()
    {
#if PLATFORM(GTK) && !USE(GTK4)
        if (m_snapshot)
            cairo_surface_destroy(m_snapshot);
#endif
        m_snapshot = nullptr;
        GRefPtr<GCancellable> cancellable = adoptGRef(g_cancellable_new());
        webkit_web_view_get_snapshot(m_webView.get(), WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE, cancellable.get(), reinterpret_cast<GAsyncReadyCallback>(onSnapshotCancelledReady), this);
        g_cancellable_cancel(cancellable.get());
        g_main_loop_run(m_mainLoop);

        return true;
    }

#if USE(GTK4)
    static cairo_surface_t* snapshotToSurface(GdkTexture* snapshot)
    {
        cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, gdk_texture_get_width(snapshot), gdk_texture_get_height(snapshot));
        gdk_texture_download(snapshot, cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface));
        cairo_surface_mark_dirty(surface);
        return surface;
    }
#elif PLATFORM(GTK)
    static cairo_surface_t* snapshotToSurface(cairo_surface_t* snapshot)
    {
        return cairo_surface_reference(snapshot);
    }
#endif

#if USE(GTK4)
    GRefPtr<GdkTexture> m_snapshot;
#elif PLATFORM(GTK)
    cairo_surface_t* m_snapshot { nullptr };
#else
    GRefPtr<WebKitImage> m_snapshot;
#endif
};

static void testWebViewColorQuadrants(SnapshotWebViewTest* test, gconstpointer)
{
    static const char* html =
        "<html>"
        "  <head>"
        "    <style type=\"text/css\">"
        "      * {"
        "        margin: 0;"
        "        padding: 0;"
        "      }"
        "      body, html {"
        "        width: 100vw;"
        "        height: 100vh;"
        "      }"
        "      div {"
        "        width: 50vw;"
        "        height: 50vh;"
        "        position: fixed;"
        "      }"
        "      #top-left { background-color: #ff0000; top: 0; left: 0 }"
        "      #top-right { background-color: #ffff00; top: 0; right: 0 }"
        "      #bottom-left { background-color: #ff00ff; bottom: 0; left: 0 }"
        "      #bottom-right { background-color: #0000ff; bottom: 0; right: 0 }"
        "    </style>"
        "  </head>"
        "  <body>"
        "    <div id=\"top-left\"></div>"
        "    <div id=\"top-right\"></div>"
        "    <div id=\"bottom-left\"></div>"
        "    <div id=\"bottom-right\"></div>"
        "  </body>"
        "</html>";

    test->showInWindow();
    test->loadHtml(html, nullptr);
    test->waitUntilLoadFinished();

    auto snapshot = test->getSnapshotAndWaitUntilReady(WEBKIT_SNAPSHOT_REGION_FULL_DOCUMENT, WEBKIT_SNAPSHOT_OPTIONS_NONE);
    g_assert_nonnull(snapshot);

#if PLATFORM(GTK)
    auto* surface = SnapshotWebViewTest::snapshotToSurface(snapshot);
    int width = cairo_image_surface_get_width(surface);
    int height = cairo_image_surface_get_height(surface);
    int stride = cairo_image_surface_get_stride(surface);

    auto dataSpan = unsafeMakeSpan(cairo_image_surface_get_data(surface), stride * height);
#else
    int width = webkit_image_get_width(snapshot.get());
    int height = webkit_image_get_height(snapshot.get());
    guint stride = webkit_image_get_stride(snapshot.get());
    GBytes* bytes = webkit_image_as_bytes(snapshot.get());

    auto dataSpan = span(bytes);
#endif

    static constexpr int BytesPerPixel = 4; // needs to stay in sync with WebKitImage's private BGRA8BytesPerPixel

    struct RGBA {
        uint8_t r, g, b, a;

        bool operator==(const RGBA& other) const = default;
    };

    auto getPixel = [&](int x, int y) -> RGBA {
        auto row = dataSpan.subspan(y * stride);
        auto pixel = row.subspan(x * BytesPerPixel, BytesPerPixel);
        // swap B and R channels
        return { pixel[2], pixel[1], pixel[0], pixel[3] };
    };

    constexpr RGBA Red     { 255, 0,   0,   255 };
    constexpr RGBA Yellow  { 255, 255, 0,   255 };
    constexpr RGBA Magenta { 255, 0,   255, 255 };
    constexpr RGBA Blue    { 0,   0,   255, 255 };

    int quadrantWidth = width / 4;
    int quadrantHeight = height / 4;

    g_assert_true(getPixel(quadrantWidth, quadrantHeight) == Red);
    g_assert_true(getPixel(3 * quadrantWidth, quadrantHeight) == Yellow);
    g_assert_true(getPixel(quadrantWidth, 3 * quadrantHeight) == Magenta);
    g_assert_true(getPixel(3 * quadrantWidth, 3 * quadrantHeight) == Blue);

#if PLATFORM(GTK)
    cairo_surface_destroy(surface);
#endif
}

#if USE(GTK4)
class PresentationWebViewTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(PresentationWebViewTest);

    explicit PresentationWebViewTest(WebKitHardwareAccelerationPolicy policy = WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER)
    {
        webkit_settings_set_hardware_acceleration_policy(webkit_web_view_get_settings(webView()), policy);
        showInWindow(320, 192);
        m_paintable = adoptGRef(gtk_widget_paintable_new(GTK_WIDGET(webView())));
        g_signal_connect(m_paintable.get(), "invalidate-contents", G_CALLBACK(+[](GdkPaintable*, PresentationWebViewTest* test) {
            ++test->m_presentations;
        }), this);
    }

    ~PresentationWebViewTest()
    {
        g_signal_handlers_disconnect_by_data(m_paintable.get(), this);
    }

    void waitForColor(uint32_t expectedColor)
    {
        auto* widget = GTK_WIDGET(webView());
        while (true) {
            unsigned lastPresentation = m_presentations;
            int width = gtk_widget_get_width(widget);
            int height = gtk_widget_get_height(widget);
            auto* snapshot = gtk_snapshot_new();
            gdk_paintable_snapshot(m_paintable.get(), snapshot, width, height);
            if (auto* node = gtk_snapshot_free_to_node(snapshot)) {
                uint32_t pixel = 0;
                auto* surface = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(&pixel), CAIRO_FORMAT_ARGB32, 1, 1, sizeof(pixel));
                auto* cr = cairo_create(surface);
                cairo_translate(cr, -width / 2, -height / 2);
                gsk_render_node_draw(node, cr);
                cairo_destroy(cr);
                cairo_surface_flush(surface);
                cairo_surface_destroy(surface);
                gsk_render_node_unref(node);
                if (pixel == expectedColor)
                    return;
            }
            while (m_presentations == lastPresentation)
                g_main_context_iteration(nullptr, TRUE);
        }
    }

    void waitForNextFrame()
    {
        // Let GTK replace the render node cached before reparenting.
        auto* frameClock = gtk_widget_get_frame_clock(GTK_WIDGET(webView()));
        g_assert_nonnull(frameClock);
        auto signalID = g_signal_connect_after(frameClock, "after-paint", G_CALLBACK(+[](GdkFrameClock*, PresentationWebViewTest* test) {
            test->quitMainLoop();
        }), this);
        gdk_frame_clock_request_phase(frameClock, GDK_FRAME_CLOCK_PHASE_AFTER_PAINT);
        g_main_loop_run(m_mainLoop);
        g_signal_handler_disconnect(frameClock, signalID);
    }

    void waitForAnimationFrames()
    {
        GUniqueOutPtr<GError> error;
        auto* value = runAsyncJavaScriptFunctionInWorldAndWaitUntilFinished(
            "let frames = 0;"
            "while (frames < 20) {"
            "    await new Promise(resolve => requestAnimationFrame(resolve));"
            "    ++frames;"
            "}"
            "return frames;", nullptr, nullptr, &error.outPtr());
        g_assert_no_error(error.get());
        g_assert_nonnull(value);
        g_assert_cmpfloat(WebViewTest::javascriptResultToNumber(value), ==, 20);
        while (g_main_context_pending(nullptr))
            g_main_context_iteration(nullptr, TRUE);
    }

    void assertAnimationFramesWithoutDamage()
    {
        // Let pending native window updates settle before counting presentations.
        waitForAnimationFrames();
        unsigned initialPresentations = m_presentations;
        waitForAnimationFrames();
        g_assert_cmpuint(m_presentations, ==, initialPresentations);
    }

    void loadPageForReparenting()
    {
        loadHtml("<!DOCTYPE html><html style='background: #0000ff; overflow: hidden'></html>", nullptr);
        waitUntilLoadFinished();
        waitForColor(0xff0000ff);
        assertAnimationFramesWithoutDamage();
    }

    unsigned m_presentations { 0 };

private:
    GRefPtr<GdkPaintable> m_paintable;
};

class AcceleratedPresentationWebViewTest : public PresentationWebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(AcceleratedPresentationWebViewTest);

    AcceleratedPresentationWebViewTest()
        : PresentationWebViewTest(WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS)
    {
    }
};

static void testWebViewPresentationWithoutDamage(PresentationWebViewTest* test, gconstpointer)
{
    test->loadHtml("<!DOCTYPE html><html style='background: #0000ff; overflow: hidden'></html>", nullptr);
    test->waitUntilLoadFinished();

    // Observe the initial paint before counting presentations from animation callbacks.
    test->waitForColor(0xff0000ff);
    unsigned initialPresentations = test->m_presentations;
    test->assertAnimationFramesWithoutDamage();

    GUniqueOutPtr<GError> error;
    auto* value = test->runJavaScriptAndWaitUntilFinished("document.documentElement.style.backgroundColor = '#ff0000';", &error.outPtr());
    g_assert_no_error(error.get());
    g_assert_nonnull(value);
    test->waitForColor(0xffff0000);
    g_assert_cmpuint(test->m_presentations, >, initialPresentations);
}

static void testWebViewPresentationAfterReparentToNewWindow(PresentationWebViewTest* test, gconstpointer)
{
    test->loadPageForReparenting();
    GRefPtr<WebKitWebView> webView = test->webView();
    auto* widget = GTK_WIDGET(webView.get());
    GRefPtr<GtkWidget> window = gtk_window_new();
    gtk_window_set_default_size(GTK_WINDOW(window.get()), gtk_widget_get_width(widget), gtk_widget_get_height(widget));

    gtk_window_set_child(GTK_WINDOW(test->m_parentWindow), nullptr);
    g_assert_false(gtk_widget_get_realized(widget));
    gtk_window_set_child(GTK_WINDOW(window.get()), widget);
    gtk_widget_show(window.get());

    test->waitForNextFrame();
    test->waitForColor(0xff0000ff);
    test->assertAnimationFramesWithoutDamage();
    gtk_window_destroy(GTK_WINDOW(window.get()));
}

static void testWebViewPresentationAfterRapidReparent(PresentationWebViewTest* test, gconstpointer)
{
    auto* window = GTK_WINDOW(test->m_parentWindow);
    // Avoid GTK retaining the focused widget repeatedly until the next frame.
    gtk_window_set_focus(window, nullptr);
    test->loadPageForReparenting();
    GRefPtr<WebKitWebView> webView = test->webView();
    for (unsigned i = 0; i < 8; ++i) {
        gtk_window_set_child(window, nullptr);
        gtk_window_set_child(window, GTK_WIDGET(webView.get()));
    }
    test->waitForNextFrame();
    test->waitForColor(0xff0000ff);
    test->assertAnimationFramesWithoutDamage();
}

static void testWebViewPresentationAfterReparentDuringLoad(PresentationWebViewTest* test, gconstpointer)
{
    test->loadPageForReparenting();
    GRefPtr<WebKitWebView> webView = test->webView();
    auto* window = GTK_WINDOW(test->m_parentWindow);
    test->loadHtml("<!DOCTYPE html><html style='background: #ff0000; overflow: hidden'></html>", nullptr);
    gtk_window_set_child(window, nullptr);
    gtk_window_set_child(window, GTK_WIDGET(webView.get()));
    test->waitUntilLoadFinished();
    test->waitForNextFrame();
    test->waitForColor(0xffff0000);
    test->assertAnimationFramesWithoutDamage();
}

static void testWebViewCloseAfterReparent(PresentationWebViewTest* test, gconstpointer)
{
    test->loadPageForReparenting();
    GRefPtr<WebKitWebView> webView = test->webView();
    auto* window = GTK_WINDOW(test->m_parentWindow);
    gtk_window_set_child(window, nullptr);
    gtk_window_set_child(window, GTK_WIDGET(webView.get()));
}

static void testWebViewCloseDuringBackSwipe(Test* test, gconstpointer)
{
    auto webView = test->createWebView();
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    webkit_settings_set_enable_back_forward_navigation_gestures(webkit_web_view_get_settings(webView.get()), TRUE);

    auto* window = gtk_window_new();
    gtk_window_set_child(GTK_WINDOW(window), GTK_WIDGET(webView.get()));
    gtk_widget_show(window);

    for (const char* path : { "/", "/?next" }) {
        webkit_web_view_load_uri(webView.get(), gServer->getURIForPath(path).legacyCStringPointer());
        while (webkit_web_view_is_loading(webView.get()))
            g_main_context_iteration(nullptr, TRUE);
    }
    g_assert_true(webkit_web_view_can_go_back(webView.get()));

    g_assert_true(webkitWebViewBaseBeginBackSwipeForTesting(WEBKIT_WEB_VIEW_BASE(webView.get())));
    gtk_window_destroy(GTK_WINDOW(window));
    webView = nullptr;
}

#endif

static void testWebViewSnapshot(SnapshotWebViewTest* test, gconstpointer)
{
    test->loadHtml("<html><head><style>html { width: 200px; height: 100px; } ::-webkit-scrollbar { display: none; }</style></head><body><p>Whatever</p></body></html>", nullptr);
    test->waitUntilLoadFinished();

    // WEBKIT_SNAPSHOT_REGION_VISIBLE returns a null snapshot when the view is not visible.
    auto snapshot1 = test->getSnapshotAndWaitUntilReady(WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE);
#if PLATFORM(WPE)
    // FIXME: View is initially visible in WPE and has a fixed hardcoded size.
    g_assert_nonnull(snapshot1.get());
#else
    g_assert_null(snapshot1);
#endif

    // WEBKIT_SNAPSHOT_REGION_FULL_DOCUMENT works even if the window is not visible.
    snapshot1 = test->getSnapshotAndWaitUntilReady(WEBKIT_SNAPSHOT_REGION_FULL_DOCUMENT, WEBKIT_SNAPSHOT_OPTIONS_NONE);

#if USE(GTK4)
    g_assert_nonnull(snapshot1);
    g_assert_true(GDK_IS_MEMORY_TEXTURE(snapshot1));

    g_assert_cmpint(gdk_texture_get_width(snapshot1), ==, 200);
    g_assert_cmpint(gdk_texture_get_height(snapshot1), ==, 100);
#elif PLATFORM(GTK)
    g_assert_nonnull(snapshot1);
    g_assert_cmpuint(cairo_surface_get_type(snapshot1), ==, CAIRO_SURFACE_TYPE_IMAGE);
    g_assert_cmpint(cairo_image_surface_get_width(snapshot1), ==, 200);
    g_assert_cmpint(cairo_image_surface_get_height(snapshot1), ==, 100);
#else
    g_assert_nonnull(snapshot1.get());
    g_assert_true(WEBKIT_IS_IMAGE(snapshot1.get()));
    // FIXME: View is initially visible in WPE and has a fixed hardcoded size.
    g_assert_cmpint(webkit_image_get_width(snapshot1.get()), ==, 1024);
    g_assert_cmpint(webkit_image_get_height(snapshot1.get()), ==, 768);
#endif

    // Show the WebView in a popup widow of 50x50 and try again with WEBKIT_SNAPSHOT_REGION_VISIBLE.
    test->showInWindow(50, 50);
    snapshot1 = test->getSnapshotAndWaitUntilReady(WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE);
#if PLATFORM(GTK)
    g_assert_nonnull(snapshot1);
    auto* surface1 = SnapshotWebViewTest::snapshotToSurface(snapshot1);
#if USE(GTK4)
    GRefPtr<GdkTexture> protectSnapshot1 = snapshot1;
    g_assert_true(GDK_IS_MEMORY_TEXTURE(snapshot1));
    g_assert_cmpint(gdk_texture_get_width(snapshot1), ==, 50);
    g_assert_cmpint(gdk_texture_get_height(snapshot1), ==, 50);
#else
    g_assert_cmpuint(cairo_surface_get_type(snapshot1), ==, CAIRO_SURFACE_TYPE_IMAGE);
    g_assert_cmpint(cairo_image_surface_get_width(snapshot1), ==, 50);
    g_assert_cmpint(cairo_image_surface_get_height(snapshot1), ==, 50);
#endif // USE(GTK)
#else
    g_assert_nonnull(snapshot1.get());
    g_assert_true(WEBKIT_IS_IMAGE(snapshot1.get()));
#if ENABLE(WPE_PLATFORM)
    if (test->m_display) {
        g_assert_cmpint(webkit_image_get_width(snapshot1.get()), ==, 50);
        g_assert_cmpint(webkit_image_get_height(snapshot1.get()), ==, 50);
    }
#endif
#endif

    // Select all text in the WebView, request a snapshot ignoring selection.
    test->selectAll();
    auto snapshot2 = test->getSnapshotAndWaitUntilReady(WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE);
#if PLATFORM(GTK)
    g_assert_nonnull(snapshot2);
    auto* surface2 = SnapshotWebViewTest::snapshotToSurface(snapshot2);
    g_assert_true(Test::cairoSurfacesEqual(surface1, surface2));
    cairo_surface_destroy(surface2);
#else
    g_assert_nonnull(snapshot2.get());
    g_assert_true(g_icon_equal(G_ICON(snapshot1.get()), G_ICON(snapshot2.get())));
#endif

    // Request a new snapshot, including the selection this time. The size should be the same but the result
    // must be different to the one previously obtained.
    snapshot2 = test->getSnapshotAndWaitUntilReady(WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_INCLUDE_SELECTION_HIGHLIGHTING);
#if PLATFORM(GTK)
    g_assert_nonnull(snapshot2);
    surface2 = SnapshotWebViewTest::snapshotToSurface(snapshot2);
#if USE(GTK4)
    g_assert_true(GDK_IS_MEMORY_TEXTURE(snapshot2));
    g_assert_cmpint(gdk_texture_get_width(snapshot1), ==, gdk_texture_get_width(snapshot2));
    g_assert_cmpint(gdk_texture_get_height(snapshot1), ==, gdk_texture_get_height(snapshot2));
#else
    g_assert_cmpuint(cairo_surface_get_type(snapshot2), ==, CAIRO_SURFACE_TYPE_IMAGE);
    g_assert_cmpint(cairo_image_surface_get_width(snapshot1), ==, cairo_image_surface_get_width(snapshot2));
    g_assert_cmpint(cairo_image_surface_get_height(snapshot1), ==, cairo_image_surface_get_height(snapshot2));
#endif // USE(GTK)
    g_assert_false(Test::cairoSurfacesEqual(surface1, surface2));
    cairo_surface_destroy(surface2);
#else // PLATFORM(GTK)
    g_assert_nonnull(snapshot2.get());
    g_assert_true(WEBKIT_IS_IMAGE(snapshot2.get()));
    g_assert_cmpint(webkit_image_get_width(snapshot1.get()), ==, webkit_image_get_width(snapshot2.get()));
    g_assert_cmpint(webkit_image_get_height(snapshot1.get()), ==, webkit_image_get_height(snapshot2.get()));
    g_assert_false(g_icon_equal(G_ICON(snapshot1.get()), G_ICON(snapshot2.get())));
#endif

    // Get a snapshot with a transparent background, the result must be different.
    snapshot2 = test->getSnapshotAndWaitUntilReady(WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_TRANSPARENT_BACKGROUND);
#if PLATFORM(GTK)
    g_assert_nonnull(snapshot2);
    surface2 = SnapshotWebViewTest::snapshotToSurface(snapshot2);
#if USE(GTK4)
    g_assert_true(GDK_IS_MEMORY_TEXTURE(snapshot2));
    g_assert_cmpint(gdk_texture_get_width(snapshot1), ==, gdk_texture_get_width(snapshot2));
    g_assert_cmpint(gdk_texture_get_height(snapshot1), ==, gdk_texture_get_height(snapshot2));
#else
    g_assert_cmpuint(cairo_surface_get_type(snapshot2), ==, CAIRO_SURFACE_TYPE_IMAGE);
    g_assert_cmpint(cairo_image_surface_get_width(snapshot1), ==, cairo_image_surface_get_width(snapshot2));
    g_assert_cmpint(cairo_image_surface_get_height(snapshot1), ==, cairo_image_surface_get_height(snapshot2));
#endif // USE(GTK)
    g_assert_false(Test::cairoSurfacesEqual(surface1, surface2));
    cairo_surface_destroy(surface2);
    cairo_surface_destroy(surface1);
#else // PLATFORM(GTK)
    g_assert_nonnull(snapshot2.get());
    g_assert_true(WEBKIT_IS_IMAGE(snapshot2.get()));
    g_assert_cmpint(webkit_image_get_width(snapshot1.get()), ==, webkit_image_get_width(snapshot2.get()));
    g_assert_cmpint(webkit_image_get_height(snapshot1.get()), ==, webkit_image_get_height(snapshot2.get()));
    g_assert_false(g_icon_equal(G_ICON(snapshot1.get()), G_ICON(snapshot2.get())));
#endif

    // Test that cancellation works.
    g_assert_true(test->getSnapshotAndCancel());
}
#endif // PLATFORM(GTK) || ENABLE(2022_GLIB_API)

#if ENABLE(NOTIFICATIONS)
class NotificationWebViewTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE_WITH_SETUP_TEARDOWN(NotificationWebViewTest, setup, teardown);

    static void setup()
    {
        WebViewTest::shouldInitializeWebViewInConstructor = false;
    }

    static void teardown()
    {
        WebViewTest::shouldInitializeWebViewInConstructor = true;
    }

    enum NotificationEvent {
        None,
        Permission,
        Shown,
        Clicked,
        OnClicked,
        Closed,
        OnClosed,
    };

    static gboolean permissionRequestCallback(WebKitWebView*, WebKitPermissionRequest *request, NotificationWebViewTest* test)
    {
        g_assert_true(WEBKIT_IS_NOTIFICATION_PERMISSION_REQUEST(request));
        g_assert_true(test->m_isExpectingPermissionRequest);
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(request));

        test->m_event = Permission;

        webkit_permission_request_allow(request);

        g_main_loop_quit(test->m_mainLoop);

        return TRUE;
    }

    static gboolean notificationClosedCallback(WebKitNotification* notification, NotificationWebViewTest* test)
    {
        g_assert_true(test->m_notification == notification);
        test->m_notification = nullptr;
        test->m_event = Closed;
        if (g_main_loop_is_running(test->m_mainLoop))
            g_main_loop_quit(test->m_mainLoop);
        return TRUE;
    }

    static gboolean notificationClickedCallback(WebKitNotification* notification, NotificationWebViewTest* test)
    {
        g_assert_true(test->m_notification == notification);
        test->m_event = Clicked;
        return TRUE;
    }

    static gboolean showNotificationCallback(WebKitWebView*, WebKitNotification* notification, NotificationWebViewTest* test)
    {
        g_assert_null(test->m_notification);
        test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(notification));
        test->m_notification = notification;
        g_signal_connect(notification, "closed", G_CALLBACK(notificationClosedCallback), test);
        g_signal_connect(notification, "clicked", G_CALLBACK(notificationClickedCallback), test);
        test->m_event = Shown;
        g_main_loop_quit(test->m_mainLoop);
        return TRUE;
    }

#if ENABLE(2022_GLIB_API)
    static void notificationsMessageReceivedCallback(WebKitUserContentManager* userContentManager, JSCValue* result, NotificationWebViewTest* test)
#else
    static void notificationsMessageReceivedCallback(WebKitUserContentManager* userContentManager, WebKitJavascriptResult* result, NotificationWebViewTest* test)
#endif
    {
        GUniquePtr<char> valueString(WebViewTest::javascriptResultToCString(result));

        if (g_str_equal(valueString.get(), "clicked"))
            test->m_event = OnClicked;
        else if (g_str_equal(valueString.get(), "closed"))
            test->m_event = OnClosed;

        g_main_loop_quit(test->m_mainLoop);
    }

    void initialize()
    {
        initializeWebView();
        g_signal_connect(m_webView.get(), "permission-request", G_CALLBACK(permissionRequestCallback), this);
        g_signal_connect(m_webView.get(), "show-notification", G_CALLBACK(showNotificationCallback), this);
#if !ENABLE(2022_GLIB_API)
        webkit_user_content_manager_register_script_message_handler(m_userContentManager.get(), "notifications");
#else
        webkit_user_content_manager_register_script_message_handler(m_userContentManager.get(), "notifications", nullptr);
#endif
        g_signal_connect(m_userContentManager.get(), "script-message-received::notifications", G_CALLBACK(notificationsMessageReceivedCallback), this);
    }

    ~NotificationWebViewTest()
    {
        g_signal_handlers_disconnect_by_data(m_webView.get(), this);
        g_signal_handlers_disconnect_by_data(m_userContentManager.get(), this);

        if (m_notification)
            g_signal_handlers_disconnect_by_data(m_notification, this);

#if !ENABLE(2022_GLIB_API)
        webkit_user_content_manager_unregister_script_message_handler(m_userContentManager.get(), "notifications");
#else
        webkit_user_content_manager_unregister_script_message_handler(m_userContentManager.get(), "notifications", nullptr);
#endif
    }

    bool hasPermission()
    {
        auto* result = runJavaScriptAndWaitUntilFinished("Notification.permission;", nullptr);
        g_assert_nonnull(result);
        GUniquePtr<char> value(javascriptResultToCString(result));
        return !g_strcmp0(value.get(), "granted");
    }

    void requestPermissionAndWaitUntilGiven()
    {
        m_event = None;
        m_isExpectingPermissionRequest = true;
        runJavaScriptAndWait("Notification.requestPermission();");
    }

    void requestNotificationAndWaitUntilShown(const char* title, const char* body)
    {
        m_event = None;

        GUniquePtr<char> jscode(g_strdup_printf("n = new Notification('%s', { body: '%s'});", title, body));
        runJavaScriptAndWait(jscode.get());
    }

    void requestNotificationAndWaitUntilShown(const char* title, const char* body, const char* tag)
    {
        m_event = None;

        GUniquePtr<char> jscode(g_strdup_printf("n = new Notification('%s', { body: '%s', tag: '%s'});", title, body, tag));
        runJavaScriptAndWait(jscode.get());
    }

    void clickNotificationAndWaitUntilClicked()
    {
        m_event = None;
        runJavaScriptAndWaitUntilFinished("n.onclick = function() { window.webkit.messageHandlers.notifications.postMessage('clicked'); }", nullptr);
        webkit_notification_clicked(m_notification);
        g_assert_cmpint(m_event, ==, Clicked);
        g_main_loop_run(m_mainLoop);
    }

    void closeNotificationAndWaitUntilClosed()
    {
        m_event = None;
        runJavaScriptAndWait("n.close()");
    }

    void closeNotificationAndWaitUntilOnClosed()
    {
        g_assert_nonnull(m_notification);
        m_event = None;
        runJavaScriptAndWaitUntilFinished("n.onclose = function() { window.webkit.messageHandlers.notifications.postMessage('closed'); }", nullptr);
        webkit_notification_close(m_notification);
        g_assert_cmpint(m_event, ==, Closed);
        g_main_loop_run(m_mainLoop);
    }

    NotificationEvent m_event { None };
    WebKitNotification* m_notification { nullptr };
    bool m_isExpectingPermissionRequest { false };
    bool m_hasPermission { false };
};

static void testWebViewNotification(NotificationWebViewTest* test, gconstpointer)
{
    test->initialize();

    // Notifications don't work with local or special schemes.
    test->loadURI(gServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    g_assert_false(test->hasPermission());

    test->requestPermissionAndWaitUntilGiven();
    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::Permission);
    g_assert_true(test->hasPermission());

    static const char* title = "This is a notification";
    static const char* body = "This is the body.";
    static const char* tag = "This is the tag.";
    test->requestNotificationAndWaitUntilShown(title, body, tag);

    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::Shown);
    g_assert_nonnull(test->m_notification);
    g_assert_cmpstr(webkit_notification_get_title(test->m_notification), ==, title);
    g_assert_cmpstr(webkit_notification_get_body(test->m_notification), ==, body);
    g_assert_cmpstr(webkit_notification_get_tag(test->m_notification), ==, tag);

    test->clickNotificationAndWaitUntilClicked();
    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::OnClicked);

    test->closeNotificationAndWaitUntilClosed();
    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::Closed);

    test->requestNotificationAndWaitUntilShown(title, body);
    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::Shown);
    g_assert_cmpstr(webkit_notification_get_tag(test->m_notification), ==, nullptr);

    test->closeNotificationAndWaitUntilOnClosed();
    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::OnClosed);

    // The first notification should be closed automatically because the tag is
    // the same. It will crash in showNotificationCallback on failure.
    test->requestNotificationAndWaitUntilShown(title, body, tag);
    test->requestNotificationAndWaitUntilShown(title, body, tag);
    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::Shown);
}

static void setInitialNotificationPermissionsAllowedCallback(WebKitWebContext* context, NotificationWebViewTest* test)
{
    GList* allowedOrigins = g_list_prepend(nullptr, webkit_security_origin_new_for_uri(makeUTF8CString(gServer->baseURL().string()).legacyCStringPointer()));
    webkit_web_context_initialize_notification_permissions(test->m_webContext.get(), allowedOrigins, nullptr);
    g_list_free_full(allowedOrigins, reinterpret_cast<GDestroyNotify>(webkit_security_origin_unref));
}

static void setInitialNotificationPermissionsDisallowedCallback(WebKitWebContext* context, NotificationWebViewTest* test)
{
    GList* disallowedOrigins = g_list_prepend(nullptr, webkit_security_origin_new_for_uri(makeUTF8CString(gServer->baseURL().string()).legacyCStringPointer()));
    webkit_web_context_initialize_notification_permissions(test->m_webContext.get(), nullptr, disallowedOrigins);
    g_list_free_full(disallowedOrigins, reinterpret_cast<GDestroyNotify>(webkit_security_origin_unref));
}

static void testWebViewNotificationInitialPermissionAllowed(NotificationWebViewTest* test, gconstpointer)
{
    g_signal_connect(test->m_webContext.get(), "initialize-notification-permissions", G_CALLBACK(setInitialNotificationPermissionsAllowedCallback), test);
    test->initialize();

    test->loadURI(gServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    g_assert_true(test->hasPermission());

    test->requestNotificationAndWaitUntilShown("This is a notification", "This is the body.");
    g_assert_cmpint(test->m_event, ==, NotificationWebViewTest::Shown);
}

static void testWebViewNotificationInitialPermissionDisallowed(NotificationWebViewTest* test, gconstpointer)
{
    g_signal_connect(test->m_webContext.get(), "initialize-notification-permissions", G_CALLBACK(setInitialNotificationPermissionsDisallowedCallback), test);
    test->initialize();

    test->loadURI(gServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    g_assert_false(test->hasPermission());
}
#endif // ENABLE(NOTIFICATIONS)

static void testWebViewIsPlayingAudio(IsPlayingAudioWebViewTest* test, gconstpointer)
{
    // The web view must be realized for the video to start playback and
    // trigger changes in WebKitWebView::is-playing-audio.
    test->showInWindow();

    // Initially, web views should always report no audio being played.
    g_assert_false(webkit_web_view_is_playing_audio(test->webView()));
    g_assert_false(webkit_web_view_get_is_muted(test->webView()));

    auto resourcePath = gBuildFilename(Test::getResourcesDir(Test::WebKit2Resources), "file-with-video.html");
    GUniquePtr<char> resourceURL(g_filename_to_uri(resourcePath.utf8(), nullptr, nullptr));
    webkit_web_view_load_uri(test->webView(), resourceURL.get());
    test->waitUntilLoadFinished();
    g_assert_false(webkit_web_view_is_playing_audio(test->webView()));

    test->runJavaScriptAndWaitUntilFinished("playVideo();", nullptr);
    if (!webkit_web_view_is_playing_audio(test->webView()))
        test->waitUntilIsPlayingAudioChanged();
    g_assert_true(webkit_web_view_is_playing_audio(test->webView()));

    // Mute the page, webkit_web_view_is_playing_audio() should still return TRUE.
    webkit_web_view_set_is_muted(test->webView(), TRUE);
    g_assert_true(webkit_web_view_get_is_muted(test->webView()));
    test->periodicallyCheckIsPlayingForAWhile();
    g_assert_true(webkit_web_view_is_playing_audio(test->webView()));
    webkit_web_view_set_is_muted(test->webView(), FALSE);
    g_assert_false(webkit_web_view_get_is_muted(test->webView()));
    g_assert_true(webkit_web_view_is_playing_audio(test->webView()));

    // Pause the video, and check again.
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('test-video').pause();", nullptr);
    if (webkit_web_view_is_playing_audio(test->webView()))
        test->waitUntilIsPlayingAudioChanged();
    g_assert_false(webkit_web_view_is_playing_audio(test->webView()));
}

static void testWebViewIsAudioMuted(WebViewTest* test, gconstpointer)
{
    g_assert_false(webkit_web_view_get_is_muted(test->webView()));
    webkit_web_view_set_is_muted(test->webView(), TRUE);
    g_assert_true(webkit_web_view_get_is_muted(test->webView()));
    webkit_web_view_set_is_muted(test->webView(), FALSE);
    g_assert_false(webkit_web_view_get_is_muted(test->webView()));
}

static void testWebViewAutoplayPolicy(WebViewTest* test, gconstpointer)
{
    WebKitWebsitePolicies* policies = webkit_web_view_get_website_policies(test->webView());
    g_assert_cmpint(webkit_website_policies_get_autoplay_policy(policies), ==, WEBKIT_AUTOPLAY_ALLOW_WITHOUT_SOUND);
}

static void testWebViewHasProtectedMedia(HasProtectedMediaWebViewTest* test, gconstpointer)
{
    GRefPtr<WebKitSettings> newSettings = adoptGRef(webkit_settings_new());
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(newSettings.get()));
    g_object_set(G_OBJECT(newSettings.get()), "enable-encrypted-media", TRUE, "disable-web-security", TRUE, NULL);
    webkit_web_view_set_settings(test->webView(), newSettings.get());

    g_signal_connect(test->webView(), "permission-request", G_CALLBACK(+[](WebKitWebView*, WebKitPermissionRequest* request, gpointer) -> gboolean {
        webkit_permission_request_allow(request);
        return TRUE;
    }), nullptr);

    // The web view must be realized for the video to start playback and
    // trigger changes in WebKitWebView::has-protected-media.
    test->showInWindow();

    // Initially, web views should always report no protected media.
    g_assert_false(webkit_web_view_has_protected_media(test->webView()));

    auto resourcePath = gBuildFilename(Test::getResourcesDir(Test::WebKit2Resources), "eme-clearkey-mse-video.html");
    GUniquePtr<char> resourceURL(g_filename_to_uri(resourcePath.utf8(), nullptr, nullptr));
    webkit_web_view_load_uri(test->webView(), resourceURL.get());
    test->waitUntilLoadFinished();
    g_assert_false(webkit_web_view_has_protected_media(test->webView()));

    test->runJavaScriptAndWaitUntilFinished("playVideo();", nullptr);
    if (!webkit_web_view_has_protected_media(test->webView()))
        test->waitUntilHasProtectedMediaChanged();
    g_assert_true(webkit_web_view_has_protected_media(test->webView()));

    test->periodicallyCheckHasProtectedMediaForAWhile();

    // Stop the video, the webview should no longer report it has protected media.
    test->runJavaScriptAndWaitUntilFinished("unloadVideo();", nullptr);
    if (webkit_web_view_has_protected_media(test->webView()))
        test->waitUntilHasProtectedMediaChanged();
    g_assert_false(webkit_web_view_has_protected_media(test->webView()));
}


#if defined(NDEBUG)
static void testWebViewIsWebProcessResponsive(WebViewTest* test, gconstpointer)
{
    static const char* hangHTML =
        "<html>"
        " <body>"
        "  <script>"
        "   setTimeout(function() {"
        "    var start = new Date().getTime();"
        "    var end = start;"
        "     while(end < start + 4000) {"
        "      end = new Date().getTime();"
        "     }"
        "    }, 500);"
        "  </script>"
        " </body>"
        "</html>";

    g_assert_true(webkit_web_view_get_is_web_process_responsive(test->webView()));
    test->loadHtml(hangHTML, nullptr);
    test->waitUntilLoadFinished();
    // Wait 1 second, so the js while loop kicks in and blocks the web process. Then try to load a new
    // page. As the web process is busy this won't work, and after 3 seconds the web process will be marked
    // as unresponsive.
    test->wait(1);
    test->loadHtml("<html></html>", nullptr);
    test->waitUntilIsWebProcessResponsiveChanged();
    g_assert_false(webkit_web_view_get_is_web_process_responsive(test->webView()));
    // 500ms after the web process is marked as unresponsive, the js while loop will finish and the process
    // will be responsive again, finishing the pending load.
    test->waitUntilLoadFinished();
    g_assert_true(webkit_web_view_get_is_web_process_responsive(test->webView()));
}
#endif // NDEBUG

static void testWebViewBackgroundColor(WebViewTest* test, gconstpointer)
{
#if PLATFORM(GTK)
#define ColorType GdkRGBA
#elif PLATFORM(WPE)
#define ColorType WebKitColor
#endif

    // White is the default background.
    ColorType rgba;
    webkit_web_view_get_background_color(test->webView(), &rgba);
    g_assert_cmpfloat(rgba.red, ==, 1);
    g_assert_cmpfloat(rgba.green, ==, 1);
    g_assert_cmpfloat(rgba.blue, ==, 1);
    g_assert_cmpfloat(rgba.alpha, ==, 1);

    // Set a different (semi-transparent red).
    rgba.red = 1;
    rgba.green = 0;
    rgba.blue = 0;
    rgba.alpha = 0.5;
    webkit_web_view_set_background_color(test->webView(), &rgba);
    g_assert_cmpfloat(rgba.red, ==, 1);
    g_assert_cmpfloat(rgba.green, ==, 0);
    g_assert_cmpfloat(rgba.blue, ==, 0);
    g_assert_cmpfloat(rgba.alpha, ==, 0.5);

#if PLATFORM(WPE)
    ColorType color;
    g_assert(webkit_color_parse(&color, "red"));
    g_assert_cmpfloat(color.red, ==, 1);
    webkit_web_view_set_background_color(test->webView(), &color);
    webkit_web_view_get_background_color(test->webView(), &rgba);
    g_assert_cmpfloat(rgba.red, ==, 1);
    g_assert_cmpfloat(rgba.green, ==, 0);
    g_assert_cmpfloat(rgba.blue, ==, 0);
    g_assert_cmpfloat(rgba.alpha, ==, 1);
#endif

    // The actual rendering can't be tested using unit tests, use
    // MiniBrowser --bg-color="<color-value>" for manually testing this API.
}

class ThemeColorWebViewTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(ThemeColorWebViewTest);

    static void themeColorChanged(GObject*, GParamSpec*, ThemeColorWebViewTest* test)
    {
        g_signal_handlers_disconnect_by_func(test->m_webView.get(), reinterpret_cast<void*>(themeColorChanged), test);
        g_main_loop_quit(test->m_mainLoop);
    }

    void testThemeColorResult()
    {
        ColorType rgba;
        g_assert_true(webkit_web_view_get_theme_color(m_webView.get(), &rgba));
        g_assert_cmpfloat(rgba.red, ==, targetColor.red);
        g_assert_cmpfloat(rgba.green, ==, targetColor.green);
        g_assert_cmpfloat(rgba.blue, ==, targetColor.blue);
        g_assert_cmpfloat(rgba.alpha, ==, targetColor.alpha);
    }

    void waitUntilThemeColorChanged()
    {
        g_signal_connect(m_webView.get(), "notify::theme-color", G_CALLBACK(themeColorChanged), this);
        g_main_loop_run(m_mainLoop);
    }

    ColorType targetColor { 0.0, 0.0, 0.0, 0.0 };
};

static void testWebViewThemeColor(ThemeColorWebViewTest* test, gconstpointer)
{
    ColorType rgba;

    test->showInWindow();

    g_assert_false(webkit_web_view_get_theme_color(test->m_webView.get(), &rgba));

    test->targetColor = ColorType(1.0, 0.0, 0.0, 1.0);
    test->loadHtml("<html style='width: 325px; height: 615px'><meta name='theme-color' content='#FF0000' /></html>", nullptr);
    test->waitUntilThemeColorChanged();
    test->testThemeColorResult();

    test->targetColor = ColorType(0.0, 1.0, 0.0, 1.0);
    test->loadHtml("<html style='width: 325px; height: 615px'><meta name='theme-color' content='#00FF00' /></html>", nullptr);
    test->waitUntilThemeColorChanged();
    test->testThemeColorResult();

    test->loadHtml("<html style='width: 325px; height: 615px'></html>", nullptr);
    test->waitUntilThemeColorChanged();
    g_assert_false(webkit_web_view_get_theme_color(test->m_webView.get(), &rgba));
}

#if PLATFORM(GTK)
static void testWebViewPreferredSize(WebViewTest* test, gconstpointer)
{
    test->loadHtml("<html style='width: 325px; height: 615px'></html>", nullptr);
    test->waitUntilLoadFinished();
    test->showInWindow();
    GtkRequisition minimunSize, naturalSize;
    gtk_widget_get_preferred_size(GTK_WIDGET(test->webView()), &minimunSize, &naturalSize);
    g_assert_cmpint(minimunSize.width, ==, 0);
    g_assert_cmpint(minimunSize.height, ==, 0);
    g_assert_cmpint(naturalSize.width, ==, 325);
    g_assert_cmpint(naturalSize.height, ==, 615);
}

#if !USE(GTK4)
static void testWebViewOffscreenWindow(WebViewTest* test, gconstpointer)
{
    GtkWidget* window = gtk_offscreen_window_new();
    gtk_container_add(GTK_CONTAINER(window), GTK_WIDGET(test->webView()));
    test->loadURI(gServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    gtk_widget_show_all(window);
    gtk_widget_destroy(window);
}
#endif
#endif

class WebViewTitleTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(WebViewTitleTest);

    static void titleChangedCallback(WebKitWebView* view, GParamSpec*, WebViewTitleTest* test)
    {
        test->m_webViewTitles.append(UTF8CString::unsafeFromUTF8(webkit_web_view_get_title(view)));
    }

    WebViewTitleTest()
    {
        g_signal_connect(m_webView.get(), "notify::title", G_CALLBACK(titleChangedCallback), this);
    }

    Vector<UTF8CString> m_webViewTitles;
};

static void testWebViewTitleChange(WebViewTitleTest* test, gconstpointer)
{
    g_assert_cmpint(test->m_webViewTitles.size(), ==, 0);

    test->loadHtml("<head><title>Page Title</title></head>", nullptr);
    test->waitUntilTitleChanged();
    g_assert_cmpint(test->m_webViewTitles.size(), ==, 1);
    ASSERT_CMP_CSTRING(test->m_webViewTitles[0], ==, "Page Title");

    test->loadHtml("<head><title>Another Page Title</title></head>", nullptr);
    test->waitUntilTitleChanged();
    g_assert_cmpint(test->m_webViewTitles.size(), ==, 2);
    ASSERT_CMP_CSTRING(test->m_webViewTitles[1], ==, "");
    test->waitUntilTitleChanged();
    g_assert_cmpint(test->m_webViewTitles.size(), ==, 3);
    /* Page title should be immediately unset when loading a new page. */
    ASSERT_CMP_CSTRING(test->m_webViewTitles[2], ==, "Another Page Title");

    test->loadHtml("<p>This page has no title!</p>", nullptr);
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_webViewTitles.size(), ==, 4);
    ASSERT_CMP_CSTRING(test->m_webViewTitles[3], ==, "");

    test->loadHtml("<script>document.title = 'one'; document.title = 'two'; document.title = 'three';</script>", nullptr);
    test->waitUntilTitleChanged();
    g_assert_cmpint(test->m_webViewTitles.size(), ==, 5);
    ASSERT_CMP_CSTRING(test->m_webViewTitles[4], ==, "three");
}

#if PLATFORM(WPE)
class FrameDisplayedTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(FrameDisplayedTest);

    static void titleChangedCallback(WebKitWebView* view, GParamSpec*, WebViewTitleTest* test)
    {
        test->m_webViewTitles.append(UTF8CString::unsafeFromUTF8(webkit_web_view_get_title(view)));
    }

    FrameDisplayedTest()
        : m_id(webkit_web_view_add_frame_displayed_callback(m_webView.get(), [](WebKitWebView*, gpointer userData) {
            auto* test = static_cast<FrameDisplayedTest*>(userData);
            if (!test->m_maxFrames)
                return;

            if (++test->m_frameCounter == test->m_maxFrames)
                RunLoop::mainSingleton().dispatch([test] { test->quitMainLoop(); });
        }, this, nullptr))
    {
        g_assert_cmpuint(m_id, >, 0);
    }

    ~FrameDisplayedTest()
    {
        webkit_web_view_remove_frame_displayed_callback(m_webView.get(), m_id);
    }

    void waitUntilFramesDisplayed(unsigned framesCount = 1)
    {
        m_maxFrames = framesCount;
        m_frameCounter = 0;
        g_main_loop_run(m_mainLoop);
    }

    unsigned m_id { 0 };
    unsigned m_frameCounter { 0 };
    unsigned m_maxFrames { 0 };
};

static void testWebViewFrameDisplayed(FrameDisplayedTest* test, gconstpointer)
{
    test->showInWindow();

    test->loadHtml("<html></html>", nullptr);
    test->waitUntilFramesDisplayed();

    test->loadHtml("<html><head><style>@keyframes fadeIn { from { opacity: 0; } }</style></head><p style='animation: fadeIn 1s infinite alternate;'>Foo</p></html>", nullptr);
    test->waitUntilFramesDisplayed(10);

    bool secondCallbackCalled = false;
    auto id = webkit_web_view_add_frame_displayed_callback(test->webView(), [](WebKitWebView*, gpointer userData) {
        auto* secondCallbackCalled = static_cast<bool*>(userData);
        *secondCallbackCalled = true;
    }, &secondCallbackCalled, nullptr);
    test->waitUntilFramesDisplayed();
    g_assert_true(secondCallbackCalled);

    secondCallbackCalled = false;
    webkit_web_view_remove_frame_displayed_callback(test->webView(), id);
    test->waitUntilFramesDisplayed();
    g_assert_false(secondCallbackCalled);

    id = webkit_web_view_add_frame_displayed_callback(test->webView(), [](WebKitWebView* webView, gpointer userData) {
        auto* id = static_cast<unsigned*>(userData);
        webkit_web_view_remove_frame_displayed_callback(webView, *id);
    }, &id, [](gpointer userData) {
        auto* id = static_cast<unsigned*>(userData);
        *id = 0;
    });
    test->waitUntilFramesDisplayed();
    g_assert_cmpuint(id, ==, 0);

    auto id2 = webkit_web_view_add_frame_displayed_callback(test->webView(), [](WebKitWebView* webView, gpointer userData) {
        auto* id = static_cast<unsigned*>(userData);
        if (*id) {
            webkit_web_view_remove_frame_displayed_callback(webView, *id);
            *id = 0;
        }
    }, &id, nullptr);

    secondCallbackCalled = false;
    id = webkit_web_view_add_frame_displayed_callback(test->webView(), [](WebKitWebView* webView, gpointer userData) {
        auto* secondCallbackCalled = static_cast<bool*>(userData);
        *secondCallbackCalled = true;
    }, &secondCallbackCalled, nullptr);
    test->waitUntilFramesDisplayed();
    g_assert_cmpuint(id, ==, 0);
    g_assert_false(secondCallbackCalled);

    webkit_web_view_remove_frame_displayed_callback(test->webView(), id2);
}
#endif

class WebViewTerminateWebProcessTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(WebViewTerminateWebProcessTest);

    static void webProcessTerminatedCallback(WebKitWebView* webView, WebKitWebProcessTerminationReason reason, WebViewTerminateWebProcessTest* test)
    {
        test->m_terminationReason = reason;
    }

    WebViewTerminateWebProcessTest()
    {
        g_signal_connect_after(m_webView.get(), "web-process-terminated", G_CALLBACK(WebViewTerminateWebProcessTest::webProcessTerminatedCallback), this);
    }

    ~WebViewTerminateWebProcessTest()
    {
        g_signal_handlers_disconnect_by_data(m_webView.get(), this);
    }

    WebKitWebProcessTerminationReason m_terminationReason { WEBKIT_WEB_PROCESS_CRASHED };
};

static void testWebViewTerminateWebProcess(WebViewTerminateWebProcessTest* test, gconstpointer)
{
    test->loadHtml("<html></html>", nullptr);
    test->waitUntilLoadFinished();
    test->m_expectedWebProcessCrash = true;
    webkit_web_view_terminate_web_process(test->webView());
    g_assert_cmpuint(test->m_terminationReason, ==, WEBKIT_WEB_PROCESS_TERMINATED_BY_API);
    g_assert_true(webkit_web_view_get_is_web_process_responsive(test->webView()));
}

#if defined(NDEBUG)
static void testWebViewTerminateUnresponsiveWebProcess(WebViewTerminateWebProcessTest* test, gconstpointer)
{
    static const char* hangHTML =
        "<html>"
        " <body>"
        "  <script>"
        "   setTimeout(function() {"
        "     while(true) { }"
        "    }, 500);"
        "  </script>"
        " </body>"
        "</html>";

    test->loadHtml(hangHTML, nullptr);
    test->waitUntilLoadFinished();
    g_assert_true(webkit_web_view_get_is_web_process_responsive(test->webView()));
    // Wait 1 second, so the js while loop kicks in and blocks the web process, and try to load a new page.
    // As the web process is busy this won't work, and after 3 seconds the web process will be marked
    // as unresponsive.
    test->wait(1);
    test->loadHtml("<html></html>", nullptr);
    test->waitUntilIsWebProcessResponsiveChanged();
    g_assert_false(webkit_web_view_get_is_web_process_responsive(test->webView()));

    // Now that the process is unresponsive, terminate it.
    test->m_expectedWebProcessCrash = true;
    test->m_terminationReason = WEBKIT_WEB_PROCESS_CRASHED;
    webkit_web_view_terminate_web_process(test->webView());
    g_assert_cmpuint(test->m_terminationReason, ==, WEBKIT_WEB_PROCESS_TERMINATED_BY_API);
    g_assert_true(webkit_web_view_get_is_web_process_responsive(test->webView()));
}
#endif // NDEBUG

static void testWebViewCORSAllowlist(WebViewTest* test, gconstpointer)
{
    webkit_web_context_register_uri_scheme(test->m_webContext.get(), "foo",
        [](WebKitURISchemeRequest* request, gpointer userData) {
            GRefPtr<GInputStream> inputStream = adoptGRef(g_memory_input_stream_new());
            auto data = "<p>foobar!</p>"_span;
            gMemoryInputStreamAddStaticData(G_MEMORY_INPUT_STREAM(inputStream.get()), data);
            webkit_uri_scheme_request_finish(request, inputStream.get(), data.size(), "text/html");
        }, nullptr, nullptr);

    char html[] = "<html><script>let foo = 0; fetch('foo://bar/baz').then(response => { foo = response.status; }).catch(err => { foo = -1; });</script></html>";

    auto waitForFooChanged = [&test]() {
        GUniqueOutPtr<GError> error;
        JSCValue* jscvalue;
        int value;
        do {
            jscvalue = test->runJavaScriptAndWaitUntilFinished("foo;", &error.outPtr());
            g_assert_no_error(error.get());
            value = jsc_value_to_int32(jscvalue);
        } while (!value);
        return value;
    };

    // Request is not allowed, foo should be 0.
    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();
    g_assert_cmpint(waitForFooChanged(), ==, -1);

    // Allowlisting host alone does not work. Path is also required. foo should remain 0.
    GUniquePtr<char*> allowlist(g_new(char*, 2));
    allowlist.get()[0] = g_strdup("foo://*");
    allowlist.get()[1] = nullptr;
    webkit_web_view_set_cors_allowlist(test->webView(), allowlist.get());

    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();
    g_assert_cmpint(waitForFooChanged(), ==, -1);

    // Finally let's properly allow our scheme. foo should now change to 42 when the request succeeds.
    allowlist.reset(g_new(char*, 2));
    allowlist.get()[0] = g_strdup("foo://*/*");
    allowlist.get()[1] = nullptr;
    webkit_web_view_set_cors_allowlist(test->webView(), allowlist.get());

    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();
    g_assert_cmpint(waitForFooChanged(), ==, 200);
}

static void testWebViewDefaultContentSecurityPolicy(WebViewTest* test, gconstpointer)
{
    GUniqueOutPtr<GError> error;
    JSCValue* value;

    // Sanity check that eval works normally.
    value = test->runJavaScriptAndWaitUntilFinished("eval('\"allowed\"')", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    GUniquePtr<char> evalValue(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(evalValue.get(), ==, "allowed");

    // Create a new web view with a policy that blocks eval().
    auto webView = test->createWebView("default-content-security-policy", "script-src 'self'", nullptr);

    // Ensure JavaScript still functions.
    value = test->runJavaScriptAndWaitUntilFinished("'allowed'", &error.outPtr(), webView.get());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    GUniquePtr<char> strValue(WebViewTest::javascriptResultToCString(value));
    g_assert_cmpstr(strValue.get(), ==, "allowed");

    // Then ensure eval is blocked.
    value = test->runJavaScriptAndWaitUntilFinished("eval('\"allowed\"')", &error.outPtr(), webView.get());
    g_assert_null(value);
    g_assert_error(error.get(), WEBKIT_JAVASCRIPT_ERROR, WEBKIT_JAVASCRIPT_ERROR_SCRIPT_FAILED);
}

static void testWebViewWebExtensionMode(WebViewTest* test, gconstpointer)
{
    GUniqueOutPtr<GError> error;
    JSCValue* value;
    static const char* html =
        "<html>"
        "  <head>"
        "    <title>unset</title>"
        "    <meta http-equiv=\"Content-Security-Policy\" content=\"script-src 'unsafe-inline';\">"
        "    <script>document.title = 'set';</script>"
        "  </head>"
        "</html>";

    // Sanity check that this HTML works as expected.
    test->loadHtml(html, nullptr);
    test->waitUntilLoadFinished();
    value = test->runJavaScriptAndWaitUntilFinished("document.title == 'set';", &error.outPtr());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));

    // Create a new web view with an extension mode that blocks the unsafe-inline keyword.
    auto webView = test->createWebView("web-extension-mode", WEBKIT_WEB_EXTENSION_MODE_MANIFESTV3, nullptr);

    // The extension CSP mode only applies to schemes that bypass CSP, so opt in to applying it to about:blank.
    g_autoptr(WebKitFeatureList) featureList = webkit_settings_get_development_features();
    WebKitFeature* feature = webkit_feature_list_find(featureList, "ContentSecurityPolicyExtensionModeAppliesToAllSchemesForTesting");
    g_assert_nonnull(feature);
    webkit_settings_set_feature_enabled(webkit_web_view_get_settings(webView.get()), feature, TRUE);

    test->loadHtml(html, nullptr, webView.get());
    test->waitUntilLoadFinished(webView.get());
    value = test->runJavaScriptAndWaitUntilFinished("document.title == 'unset';", &error.outPtr(), webView.get());
    g_assert_nonnull(value);
    g_assert_no_error(error.get());
    g_assert_true(WebViewTest::javascriptResultToBoolean(value));
}

static void testWebViewDisableWebSecurity(WebViewTest* test, gconstpointer)
{
    webkit_web_context_register_uri_scheme(test->m_webContext.get(), "foo",
        [](WebKitURISchemeRequest* request, gpointer userData) {
            GRefPtr<GInputStream> inputStream = adoptGRef(g_memory_input_stream_new());
            auto data = "<p>foobar!</p>"_span;
            gMemoryInputStreamAddStaticData(G_MEMORY_INPUT_STREAM(inputStream.get()), data);
            webkit_uri_scheme_request_finish(request, inputStream.get(), data.size(), "text/html");
        }, nullptr, nullptr);

    char html[] = "<html><script>let foo = 0; fetch('foo://bar/baz').then(response => { foo = response.status; }).catch(err => { foo = -1; });</script></html>";

    auto waitForFooChanged = [&test]() {
        int fooValue;
        do {
            GUniqueOutPtr<GError> error;
            JSCValue* jscvalue = test->runJavaScriptAndWaitUntilFinished("foo;", &error.outPtr());
            g_assert_no_error(error.get());
            fooValue = jsc_value_to_int32(jscvalue);
        } while (!fooValue);
        return fooValue;
    };

    // By default web security is enabled, request is not allowed, foo should be -1.
    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();
    g_assert_cmpint(waitForFooChanged(), ==, -1);

    WebKitSettings* settings = webkit_web_view_get_settings(test->webView());
    // Disable web security, now we can request forbidden content
    webkit_settings_set_disable_web_security(settings, TRUE);

    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();
    g_assert_cmpint(waitForFooChanged(), ==, 200);
}

static void testWebViewEnableHTML5Database(WebViewTest* test, gconstpointer)
{
    char html[] = "<html><script>let foo = 0; try { indexedDB.open(\"library\"); foo = 200; } catch { foo = -1; };</script></html>";

    auto waitForFooChanged = [&test]() {
        int fooValue;
        do {
            GUniqueOutPtr<GError> error;
            JSCValue* jscvalue = test->runJavaScriptAndWaitUntilFinished("foo;", &error.outPtr());
            g_assert_no_error(error.get());
            fooValue = jsc_value_to_int32(jscvalue);
        } while (!fooValue);
        return fooValue;
    };

    // By default indexedDB API is enabled, there should not be an exception after calling indexedDB API, foo should be 200.
    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();
    g_assert_cmpint(waitForFooChanged(), ==, 200);

    WebKitSettings* settings = webkit_web_view_get_settings(test->webView());
    // Disable indexedDB API, any call with indexedDB API will throw an exception, so foo should be -1.
    webkit_settings_set_enable_html5_database(settings, FALSE);

    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();
    g_assert_cmpint(waitForFooChanged(), ==, -1);
}

static void testWebViewLoadAlternateHTMLFromPageWithCSP(WebViewTest* test, gconstpointer)
{
    char html[] = "<html><head><meta http-equiv=\"Content-Security-Policy\" content=\"script-src 'none'\"/></html>";
    char alternateHTML[] = "<html><head></head><body><script>test=true</script></body></html>";
    GUniqueOutPtr<GError> error;

    webkit_web_view_load_html(test->webView(), html, "http://example.com");
    test->waitUntilLoadFinished();

    webkit_web_view_load_alternate_html(test->webView(), alternateHTML, "about:error", nullptr);
    test->waitUntilLoadFinished();
    test->runJavaScriptAndWaitUntilFinished("test === true", &error.outPtr());
    g_assert_no_error(error.get());
}

static void serverCallback(SoupServer* server, SoupServerMessage* message, const char* path, GHashTable*, gpointer)
{
    if (soup_server_message_get_method(message) != SOUP_METHOD_GET) {
        soup_server_message_set_status(message, SOUP_STATUS_NOT_IMPLEMENTED, nullptr);
        return;
    }

    if (g_str_equal(path, "/application-manifest")) {
        static const char html[] = "<html><head><link rel='manifest' href='/application-manifest.json'></head><body></body></html>";
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        soup_server_message_set_response(message, "text/html", SOUP_MEMORY_STATIC, html, strlen(html));
    } else if (g_str_equal(path, "/application-manifest.json")) {
        static const char manifest[] = "{\"name\":\"WebKit PWA\",\"short_name\":\"PWA\",\"description\":\"An application manifest test.\",\"start_url\":\"/application/\",\"scope\":\"/application/\",\"display\":\"standalone\",\"background_color\":\"#ff0000\",\"theme_color\":\"#0000ff\",\"color_scheme_dark\":{\"background_color\":\"#00ff00\"},\"icons\":[{\"src\":\"/icon.png\",\"sizes\":\"48x48 96x96\",\"type\":\"image/png\",\"purpose\":\"any maskable\"}],\"shortcuts\":[{\"name\":\"Compose\",\"url\":\"application/compose\",\"icons\":[{\"src\":\"shortcut-icon.png\",\"sizes\":\"32x32\",\"type\":\"image/png\",\"purpose\":\"monochrome\"}]},{\"name\":\"Settings\",\"url\":\"settings\"}],\"arbitrary_string\":\"value\",\"arbitrary_boolean\":true,\"arbitrary_integer\":42,\"arbitrary_number\":2.5,\"arbitrary_null\":null,\"arbitrary_object\":{\"nested\":\"value\"},\"arbitrary_array\":[1,\"two\",false]}";
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        soup_message_headers_append(soup_server_message_get_response_headers(message), "Access-Control-Allow-Origin", "*");
        soup_server_message_set_response(message, "application/manifest+json", SOUP_MEMORY_STATIC, manifest, strlen(manifest));
    } else if (g_str_equal(path, "/icon.png") || g_str_equal(path, "/shortcut-icon.png")) {
        static const guint8 icon[] = {
            0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
            0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4,
            0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41, 0x54, 0x08, 0xD7, 0x63, 0xF8, 0xCF, 0xC0, 0xF0,
            0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99, 0x3D, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
            0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82
        };
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        soup_server_message_set_response(message, "image/png", SOUP_MEMORY_STATIC, reinterpret_cast<const char*>(icon), sizeof(icon));
    } else if (g_str_equal(path, "/")) {
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        soup_message_body_complete(soup_server_message_get_response_body(message));
    } else
        soup_server_message_set_status(message, SOUP_STATUS_NOT_FOUND, nullptr);
}

void beforeAll()
{
    gServer = new WebKitTestServer();
    gServer->run(serverCallback);

    WebViewTest::add("WebKitWebView", "web-context", testWebViewWebContext);
    WebViewTest::add("WebKitWebView", "web-context-lifetime", testWebViewWebContextLifetime);
    WebViewTest::add("WebKitWebView", "close-quickly", testWebViewCloseQuickly);
#if PLATFORM(WPE)
#if USE(LIBWPE)
    Test::add("WebKitWebView", "backend", testWebViewWebBackend);
#endif
#if ENABLE(WPE_PLATFORM)
    WebViewTest::add("WebKitWebView", "display", testWebViewDisplay);
    WebViewTest::add("WebKitWebView", "wpe-view", testWebViewWPEView);
#endif
#endif
    WebViewTest::add("WebKitWebView", "ephemeral", testWebViewEphemeral);
    WebViewTest::add("WebKitWebView", "custom-charset", testWebViewCustomCharset);
    WebViewTest::add("WebKitWebView", "settings", testWebViewSettings);
    WebViewTest::add("WebKitWebView", "zoom-level", testWebViewZoomLevel);
    WebViewTest::add("WebKitWebView", "magnification", testWebViewMagnification);
#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
    WebViewTest::add("WebKitWebView", "pinch-zoom", testWebViewPinchZoom);
    WebViewTest::add("WebKitWebView", "pinch-zoom-touch-action", testWebViewPinchZoomTouchAction);
    WebViewTest::add("WebKitWebView", "pinch-zoom-frames", testWebViewPinchZoomFrames);
    WebViewTest::add("WebKitWebView", "two-finger-scroll", testWebViewTwoFingerScroll);
    WebViewTest::add("WebKitWebView", "double-tap", testWebViewDoubleTap);
#endif
    WebViewTest::add("WebKitWebView", "run-javascript", testWebViewRunJavaScript);
    WebViewTest::add("WebKitWebView", "run-javascript-without-user-gesture", testWebViewRunJavaScriptWithoutUserGesture);
    WebViewTest::add("WebKitWebView", "run-async-js-functions", testWebViewRunAsyncFunctions);
#if ENABLE(FULLSCREEN_API)
    FullScreenClientTest::add("WebKitWebView", "fullscreen", testWebViewFullScreen);
    FullScreenClientTest::add("WebKitWebView", "fullscreen-web-process-terminated", testWebViewFullScreenWebProcessTerminated);
#endif
    WebViewTest::add("WebKitWebView", "can-show-mime-type", testWebViewCanShowMIMEType);
    // FIXME: implement mouse clicks in WPE.
#if PLATFORM(GTK)
    FormClientTest::add("WebKitWebView", "submit-form", testWebViewSubmitForm);
#endif
    SaveWebViewTest::add("WebKitWebView", "save", testWebViewSave);
#if PLATFORM(GTK) || ENABLE(2022_GLIB_API)
    SnapshotWebViewTest::add("WebKitWebView", "snapshot", testWebViewSnapshot);
    SnapshotWebViewTest::add("WebKitWebView", "snapshot-color-quadrants", testWebViewColorQuadrants);
#endif
#if USE(GTK4)
    PresentationWebViewTest::add("WebKitWebView", "presentation-without-damage", testWebViewPresentationWithoutDamage);
    PresentationWebViewTest::add("WebKitWebView", "presentation-after-reparent-to-new-window", testWebViewPresentationAfterReparentToNewWindow);
    PresentationWebViewTest::add("WebKitWebView", "presentation-after-rapid-reparent", testWebViewPresentationAfterRapidReparent);
    PresentationWebViewTest::add("WebKitWebView", "presentation-after-reparent-during-load", testWebViewPresentationAfterReparentDuringLoad);
    PresentationWebViewTest::add("WebKitWebView", "close-after-reparent", testWebViewCloseAfterReparent);
    Test::add("WebKitWebView", "close-during-back-swipe", testWebViewCloseDuringBackSwipe);
    AcceleratedPresentationWebViewTest::add("WebKitWebView", "accelerated-presentation-without-damage", [](AcceleratedPresentationWebViewTest* test, gconstpointer data) {
        testWebViewPresentationWithoutDamage(test, data);
    });
#endif
    WebViewTest::add("WebKitWebView", "page-visibility", testWebViewPageVisibility);
    WebViewTest::add("WebKitWebView", "document-focus", testWebViewDocumentFocus);
    WebViewTest::add("WebKitWebView", "rendering-after-empty-size", testWebViewRenderingAfterEmptySize);
#if ENABLE(NOTIFICATIONS)
    NotificationWebViewTest::add("WebKitWebView", "notification", testWebViewNotification);
    NotificationWebViewTest::add("WebKitWebView", "notification-initial-permission-allowed", testWebViewNotificationInitialPermissionAllowed);
    NotificationWebViewTest::add("WebKitWebView", "notification-initial-permission-disallowed", testWebViewNotificationInitialPermissionDisallowed);
#endif
    IsPlayingAudioWebViewTest::add("WebKitWebView", "is-playing-audio", testWebViewIsPlayingAudio);
    HasProtectedMediaWebViewTest::add("WebKitWebView", "has-protected-media", testWebViewHasProtectedMedia);
    WebViewTest::add("WebKitWebView", "background-color", testWebViewBackgroundColor);
    ThemeColorWebViewTest::add("WebKitWebView", "theme-color", testWebViewThemeColor);
#if PLATFORM(GTK)
    WebViewTest::add("WebKitWebView", "preferred-size", testWebViewPreferredSize);
#if !USE(GTK4)
    WebViewTest::add("WebKitWebView", "offscreen-window", testWebViewOffscreenWindow);
#endif
#endif
    WebViewTitleTest::add("WebKitWebView", "title-change", testWebViewTitleChange);
#if PLATFORM(WPE)
    FrameDisplayedTest::add("WebKitWebView", "frame-displayed", testWebViewFrameDisplayed);
#endif
    WebViewTest::add("WebKitWebView", "is-audio-muted", testWebViewIsAudioMuted);
    WebViewTest::add("WebKitWebView", "autoplay-policy", testWebViewAutoplayPolicy);
    WebViewTerminateWebProcessTest::add("WebKitWebView", "terminate-web-process", testWebViewTerminateWebProcess);
#if defined(NDEBUG)
    // ResponsivenessTimer::mayBecomeUnresponsive() short-circuits to false in
    // Debug builds, so the web process is never reported as unresponsive and
    // these tests would hang waiting for the property change.
    WebViewTest::add("WebKitWebView", "is-web-process-responsive", testWebViewIsWebProcessResponsive);
    WebViewTerminateWebProcessTest::add("WebKitWebView", "terminate-unresponsive-web-process", testWebViewTerminateUnresponsiveWebProcess);
#endif
    WebViewTest::add("WebKitWebView", "cors-allowlist", testWebViewCORSAllowlist);
    WebViewTest::add("WebKitWebView", "default-content-security-policy", testWebViewDefaultContentSecurityPolicy);
    WebViewTest::add("WebKitWebView", "web-extension-mode", testWebViewWebExtensionMode);
    WebViewTest::add("WebKitWebView", "disable-web-security", testWebViewDisableWebSecurity);
    WebViewTest::add("WebKitWebView", "enable-html5-database", testWebViewEnableHTML5Database);
    WebViewTest::add("WebKitWebView", "load-alternate-html-from-page-with-csp", testWebViewLoadAlternateHTMLFromPageWithCSP);
#if ENABLE(2022_GLIB_API) && ENABLE(APPLICATION_MANIFEST)
    ApplicationManifestWebViewTest::add("WebKitWebView", "application-manifest", testWebViewApplicationManifest);
#endif
}

void afterAll()
{
}
