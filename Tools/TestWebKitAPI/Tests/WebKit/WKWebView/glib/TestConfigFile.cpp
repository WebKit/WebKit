/*
 * Copyright (C) 2026 Igalia S.L.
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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#include "WebViewTest.h"
#include <glib/gstdio.h>
#include <wtf/glib/GUniquePtr.h>

static const char systemConfig[] =
    "[Features]\n"
    "CSSScrollAnchoring=true\n"
    "WebGL=false\n"
    "NoSuchFeature=true\n"
    "DefaultFontSize=true\n" // Not a boolean preference.
    "RequestIdleCallback=maybe\n"
    "SecureContextChecks=false\n"
    "[Environment]\n"
    "JSC_alwaysUseSharedArrayBuffer=true\n"
    "JSC_useWasm=false\n"
    "WEBKIT_TEST_MARKUP=</script><script>window.injected = true</script>\n";

// Wins over the system file.
static const char userConfig[] =
    "[Features]\n"
    "CSSScrollAnchoringEnabled=false\n";

static WebKitFeature* findFeature(WebKitFeatureList* features, const char* identifier)
{
    auto* feature = webkit_feature_list_find(features, identifier);
    g_assert_nonnull(feature);
    return feature;
}

static void testConfigFileFeatures(Test*, gconstpointer)
{
    g_autoptr(WebKitFeatureList) features = webkit_settings_get_all_features();
    auto* scrollAnchoring = findFeature(features, "CSSScrollAnchoring");
    g_assert_false(webkit_feature_get_default_value(scrollAnchoring));

    GRefPtr<WebKitSettings> settings = adoptGRef(webkit_settings_new());
    g_assert_false(webkit_settings_get_feature_enabled(settings.get(), scrollAnchoring));

    g_assert_false(webkit_feature_get_default_value(findFeature(features, "SecureContextChecks")));
}

static void testConfigFileProperties(Test*, gconstpointer)
{
    g_autoptr(GTypeClass) settingsClass = static_cast<GTypeClass*>(g_type_class_ref(WEBKIT_TYPE_SETTINGS));
    auto* property = g_object_class_find_property(G_OBJECT_CLASS(settingsClass), "enable-webgl");
    g_assert_false(g_value_get_boolean(g_param_spec_get_default_value(property)));

    GRefPtr<WebKitSettings> settings = adoptGRef(webkit_settings_new());
    g_assert_false(webkit_settings_get_enable_webgl(settings.get()));

    // The application wins.
    settings = adoptGRef(webkit_settings_new_with_settings("enable-webgl", TRUE, nullptr));
    g_assert_true(webkit_settings_get_enable_webgl(settings.get()));
}

static void testConfigFileWebProcess(WebViewTest* test, gconstpointer)
{
    test->loadHtml("<html></html>", nullptr);
    test->waitUntilLoadFinished();
    test->assertJavaScriptBecomesTrue("!CSS.supports('overflow-anchor', 'none')");

    // From [Environment], except JSC_useWasm, which beforeAll() sets in the UI process.
    test->assertJavaScriptBecomesTrue("typeof SharedArrayBuffer === 'function'");
#if ENABLE(WEBASSEMBLY)
    test->assertJavaScriptBecomesTrue("typeof WebAssembly === 'object'");
#endif
}

static void testConfigFileApplicationOverride(WebViewTest* test, gconstpointer)
{
    g_autoptr(WebKitFeatureList) features = webkit_settings_get_all_features();
    auto* settings = webkit_web_view_get_settings(test->webView());
    webkit_settings_set_feature_enabled(settings, findFeature(features, "CSSScrollAnchoring"), TRUE);

    test->loadHtml("<html></html>", nullptr);
    test->waitUntilLoadFinished();
    test->assertJavaScriptBecomesTrue("CSS.supports('overflow-anchor', 'none')");
}

static void testConfigFilePage(WebViewTest* test, gconstpointer)
{
    test->loadURI("webkit://config");
    test->waitUntilLoadFinished();
    auto assertRow = [&](const char* name, const char* expected) {
        GUniquePtr<char> script(g_strdup_printf("[...document.querySelectorAll('tr')].filter(row => row.cells[0].innerText == '%s').map(row => row.cells[1].innerText).join() == '%s'", name, expected));
        test->assertJavaScriptBecomesTrue(script.get());
    };
    for (const char* directory : { g_get_user_config_dir(), g_get_system_config_dirs()[0] }) {
        GUniquePtr<char> path(g_build_filename(directory, CONFIG_SUBDIR, "webkit.conf", nullptr));
        assertRow(path.get(), "Loaded");
    }
    // Both files set this feature, the user file wins.
    assertRow("CSSScrollAnchoringEnabled", "file: false, upstream default: true, this page: false");
    assertRow("NoSuchFeature", "unknown feature");
    assertRow("JSC_alwaysUseSharedArrayBuffer", "true");
    assertRow("JSC_useWasm", "Overridden by the UI process environment");
    assertRow("WEBKIT_TEST_MARKUP", "<\\/script><script>window.injected = true<\\/script>");
    test->assertJavaScriptBecomesTrue("!window.injected");
}

static void writeConfigFile(const char* configDirectory, const char* contents)
{
    GUniquePtr<char> directory(g_build_filename(configDirectory, CONFIG_SUBDIR, nullptr));
    g_assert_cmpint(g_mkdir_with_parents(directory.get(), 0700), ==, 0);
    GUniquePtr<char> path(g_build_filename(directory.get(), "webkit.conf", nullptr));
    g_assert_true(g_file_set_contents(path.get(), contents, -1, nullptr));
}

void beforeAll()
{
    g_unsetenv("WEBKIT_DISABLE_CONFIG_FILE");
    writeConfigFile(g_get_system_config_dirs()[0], systemConfig);
    writeConfigFile(g_get_user_config_dir(), userConfig);
    g_setenv("JSC_useWasm", "true", TRUE);

    g_test_expect_message(nullptr, G_LOG_LEVEL_WARNING, "*NoSuchFeature*unknown feature*");
    g_test_expect_message(nullptr, G_LOG_LEVEL_WARNING, "*DefaultFontSize*unknown feature*");
    g_test_expect_message(nullptr, G_LOG_LEVEL_WARNING, "*Ignoring RequestIdleCallback in webkit.conf*");
    g_autoptr(WebKitFeatureList) features = webkit_settings_get_all_features(); // Reads webkit.conf.
    g_test_assert_expected_messages();

    Test::add("WebKitConfigFile", "features", testConfigFileFeatures);
    Test::add("WebKitConfigFile", "properties", testConfigFileProperties);
    WebViewTest::add("WebKitConfigFile", "web-process", testConfigFileWebProcess);
    WebViewTest::add("WebKitConfigFile", "application-override", testConfigFileApplicationOverride);
    WebViewTest::add("WebKitConfigFile", "page", testConfigFilePage);
}

void afterAll()
{
}
