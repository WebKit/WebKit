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
#include <wtf/glib/GUniquePtr.h>

static const char defaultsFile[] =
    "[Environment]\n"
    "JSC_alwaysUseSharedArrayBuffer=true\n"
    "JSC_useWasm=false\n"
    "\n"
    "[Features]\n"
    "CSSScrollAnchoringEnabled=false\n"
    "JavaScriptCanAccessClipboard=true\n"
    "NoSuchFeature=true\n"
    "DefaultFontSize=true\n"
    "ThreadedScrollingEnabled=false\n"
    "WebSecurity=maybe\n"
    "NotUTF8\xff=true\n"
    "\n"
    "[Feature]\n"
    "RequestIdleCallback=false\n";

static WebKitFeature* findFeature(WebKitFeatureList* features, const char* identifier)
{
    auto* feature = webkit_feature_list_find(features, identifier);
    g_assert_nonnull(feature);
    return feature;
}

static void testDefaultsFileFeatures(Test*, gconstpointer)
{
    g_autoptr(WebKitFeatureList) features = webkit_settings_get_all_features();
    auto* scrollAnchoring = findFeature(features, "CSSScrollAnchoring");
    g_assert_false(webkit_feature_get_default_value(scrollAnchoring));

    GRefPtr<WebKitSettings> settings = adoptGRef(webkit_settings_new());
    g_assert_false(webkit_settings_get_feature_enabled(settings.get(), scrollAnchoring));
}

static void testDefaultsFileProperties(Test*, gconstpointer)
{
    g_autoptr(GTypeClass) settingsClass = static_cast<GTypeClass*>(g_type_class_ref(WEBKIT_TYPE_SETTINGS));
    auto* property = g_object_class_find_property(G_OBJECT_CLASS(settingsClass), "javascript-can-access-clipboard");
    g_assert_true(g_value_get_boolean(g_param_spec_get_default_value(property)));

    GRefPtr<WebKitSettings> settings = adoptGRef(webkit_settings_new());
    g_assert_true(webkit_settings_get_javascript_can_access_clipboard(settings.get()));

    // The application wins.
    settings = adoptGRef(webkit_settings_new_with_settings("javascript-can-access-clipboard", FALSE, nullptr));
    g_assert_false(webkit_settings_get_javascript_can_access_clipboard(settings.get()));
}

static void assertEvaluatesTo(WebViewTest* test, const char* script, const char* expected)
{
    GUniqueOutPtr<GError> error;
    auto* result = test->runJavaScriptAndWaitUntilFinished(script, &error.outPtr());
    g_assert_no_error(error.get());
    GUniquePtr<char> value(WebViewTest::javascriptResultToCString(result));
    g_assert_cmpstr(value.get(), ==, expected);
}

static void testDefaultsFileWebProcess(WebViewTest* test, gconstpointer)
{
    test->loadHtml("<html></html>", nullptr);
    test->waitUntilLoadFinished();
    assertEvaluatesTo(test, "String(CSS.supports('overflow-anchor', 'none'))", "false");

    // [Environment], unless inherited from beforeAll().
    assertEvaluatesTo(test, "typeof SharedArrayBuffer", "function");
#if ENABLE(WEBASSEMBLY)
    assertEvaluatesTo(test, "typeof WebAssembly", "object");
#endif
}

static void testDefaultsFileApplicationOverride(WebViewTest* test, gconstpointer)
{
    g_autoptr(WebKitFeatureList) features = webkit_settings_get_all_features();
    auto* settings = webkit_web_view_get_settings(test->webView());
    webkit_settings_set_feature_enabled(settings, findFeature(features, "CSSScrollAnchoring"), TRUE);

    test->loadHtml("<html></html>", nullptr);
    test->waitUntilLoadFinished();
    assertEvaluatesTo(test, "String(CSS.supports('overflow-anchor', 'none'))", "true");
}

void beforeAll()
{
    GUniquePtr<char> path(g_build_filename(Test::dataDirectory(), "defaults.conf", nullptr));
    g_assert_true(g_file_set_contents(path.get(), defaultsFile, -1, nullptr));
    g_setenv("WEBKIT_DEFAULTS_FILE", path.get(), TRUE);
    g_setenv("JSC_useWasm", "true", TRUE);

    // Invalid entries are reported once, in this order.
    g_test_expect_message(nullptr, G_LOG_LEVEL_MESSAGE, "*unknown group Feature,*");
    g_test_expect_message(nullptr, G_LOG_LEVEL_MESSAGE, "*NoSuchFeature is not a boolean preference*");
    g_test_expect_message(nullptr, G_LOG_LEVEL_MESSAGE, "*DefaultFontSize is not a boolean preference*");
    g_test_expect_message(nullptr, G_LOG_LEVEL_MESSAGE, "*ThreadedScrollingEnabled is set by the port*");
    g_test_expect_message(nullptr, G_LOG_LEVEL_MESSAGE, "*invalid value for WebSecurity*");
    g_test_expect_message(nullptr, G_LOG_LEVEL_MESSAGE, "*key is not valid UTF-8*");
    g_autoptr(WebKitFeatureList) features = webkit_settings_get_all_features(); // Builds the defaults.
    g_test_assert_expected_messages();

    Test::add("WebKitDefaultsFile", "features", testDefaultsFileFeatures);
    Test::add("WebKitDefaultsFile", "properties", testDefaultsFileProperties);
    WebViewTest::add("WebKitDefaultsFile", "web-process", testDefaultsFileWebProcess);
    WebViewTest::add("WebKitDefaultsFile", "application-override", testDefaultsFileApplicationOverride);
}

void afterAll()
{
}
