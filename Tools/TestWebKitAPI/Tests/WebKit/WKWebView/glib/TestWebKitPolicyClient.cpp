
/*
 * Copyright (C) 2012 Igalia S.L.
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

#include "LoadTrackingTest.h"
#include "WebKitTestServer.h"
#include "WebKitWebsitePolicies.h"
#include <algorithm>
#include <wtf/glib/GLibExtras.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/text/CString.h>

static WebKitTestServer* kServer;

static GUniquePtr<char> gLastRequestUserAgent;
static bool gLastRequestReceivedGPCHeader;

class PolicyClientTest: public LoadTrackingTest {
public:
    MAKE_GLIB_TEST_FIXTURE(PolicyClientTest);

    enum PolicyDecisionResponse {
        Use,
        UseWithPolicy,
        Ignore,
        Download,
        None
    };

#if ENABLE(2022_GLIB_API)
    static void testHandlerMessageReceivedCallback(WebKitUserContentManager* userContentManager, JSCValue* result, PolicyClientTest* test)
#else
    static void testHandlerMessageReceivedCallback(WebKitUserContentManager* userContentManager, WebKitJavascriptResult* result, PolicyClientTest* test)
#endif
    {
        GUniquePtr<char> valueString(WebViewTest::javascriptResultToCString(result));
        if (g_str_equal(valueString.get(), "autoplayed"))
            test->m_autoplayed = true;
        else if (g_str_equal(valueString.get(), "did-not-play"))
            test->m_autoplayed = false;

        g_main_loop_quit(test->m_mainLoop);
    }

    static gboolean quitMainLoopLater(GMainLoop* loop)
    {
        g_main_loop_quit(loop);
        return FALSE;
    }

    static void respondToPolicyDecision(PolicyClientTest* test, WebKitPolicyDecision* decision)
    {
        switch (test->m_policyDecisionResponse) {
        case Use:
            webkit_policy_decision_use(decision);
            break;
        case UseWithPolicy:
            webkit_policy_decision_use_with_policies(decision, test->m_websitePolicies.get());
            break;
        case Ignore:
            webkit_policy_decision_ignore(decision);
            break;
        case Download:
            webkit_policy_decision_download(decision);
            break;
        case None:
            break;
        }

        if (test->m_haltMainLoopAfterMakingDecision)
            g_idle_add(reinterpret_cast<GSourceFunc>(quitMainLoopLater), test->m_mainLoop);
    }

    static gboolean respondToPolicyDecisionLater(PolicyClientTest* test)
    {
        respondToPolicyDecision(test, test->m_previousPolicyDecision.get());
        test->m_previousPolicyDecision = nullptr;
        return FALSE;
    }

    static gboolean decidePolicyCallback(WebKitWebView* webView, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, PolicyClientTest* test)
    {
        if (test->m_policyDecisionTypeFilter != type)
            return FALSE;

        test->m_previousPolicyDecision = decision;
        if (test->m_respondToPolicyDecisionAsynchronously) {
            g_idle_add(reinterpret_cast<GSourceFunc>(respondToPolicyDecisionLater), test);
            return TRUE;
        }

        respondToPolicyDecision(test, decision);

        // We return FALSE here to ensure that the default policy decision
        // handler doesn't override whatever we use here.
        return FALSE;
    }

    PolicyClientTest()
        : LoadTrackingTest()
    {
        g_signal_connect(m_webView.get(), "decide-policy", G_CALLBACK(decidePolicyCallback), this);
#if !ENABLE(2022_GLIB_API)
        webkit_user_content_manager_register_script_message_handler(m_userContentManager.get(), "testHandler");
#else
        webkit_user_content_manager_register_script_message_handler(m_userContentManager.get(), "testHandler", nullptr);
#endif
        g_signal_connect(m_userContentManager.get(), "script-message-received::testHandler", G_CALLBACK(testHandlerMessageReceivedCallback), this);
    }

    bool loadURIAndWaitForAutoPlayed(const char* uri, WebKitAutoplayPolicy policy)
    {
        m_autoplayed = std::nullopt;
        m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("autoplay", policy, nullptr));
        m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;

        loadURI(uri);
        // Run until the user content messages come back from the test HTML.
        g_main_loop_run(m_mainLoop);
        return m_autoplayed.value_or(false);
    }

    bool runJSAndWaitForAutoPlayed(const char* script)
    {
        runJavaScriptWithoutForcedUserGesturesAndWaitUntilFinished(script, nullptr);

        // Spin until autoplay status is reported, the run JS API can
        // complete its main loop before the promises in autoplay-check fire.
        while (!m_autoplayed.has_value())
            g_main_loop_run(m_mainLoop);

        return *m_autoplayed;
    }

    // Load a URI (responding to the navigation policy decision with whatever
    // m_policyDecisionResponse/m_websitePolicies are currently set to) and return
    // the User-Agent the server received for the main resource request.
    UTF8CString loadAndGetServerUserAgent(const UTF8CString& uri)
    {
        gLastRequestUserAgent = nullptr;
        loadURI(uri);
        waitUntilLoadFinished();
        return UTF8CString::unsafeFromUTF8(gLastRequestUserAgent ? gLastRequestUserAgent.get() : "");
    }

    PolicyDecisionResponse m_policyDecisionResponse { None };
    int m_policyDecisionTypeFilter { 0 };
    bool m_respondToPolicyDecisionAsynchronously { false };
    bool m_haltMainLoopAfterMakingDecision { false };
    std::optional<bool> m_autoplayed;
    GRefPtr<WebKitPolicyDecision> m_previousPolicyDecision;
    GRefPtr<WebKitWebsitePolicies> m_websitePolicies;
};

static void testNavigationPolicy(PolicyClientTest* test, gconstpointer)
{
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION;

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->loadHtml("<html/>", "http://webkitgtk.org/");
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 3);

    // Ideally we'd like to have a more intensive test here, but it's still pretty tricky
    // to trigger different types of navigations with the GTK+ WebKit2 API.
    WebKitNavigationPolicyDecision* decision = WEBKIT_NAVIGATION_POLICY_DECISION(test->m_previousPolicyDecision.get());
    WebKitNavigationAction* navigationAction = webkit_navigation_policy_decision_get_navigation_action(decision);
    g_assert_cmpint(webkit_navigation_action_get_navigation_type(navigationAction), ==, WEBKIT_NAVIGATION_TYPE_OTHER);
    g_assert_cmpint(webkit_navigation_action_get_mouse_button(navigationAction), ==, 0);
    g_assert_cmpint(webkit_navigation_action_get_modifiers(navigationAction), ==, 0);
    g_assert_false(webkit_navigation_action_is_redirect(navigationAction));
    g_assert_null(webkit_navigation_action_get_frame_name(navigationAction));
    WebKitFrameInfo* sourceFrameInfo = webkit_navigation_action_get_source_frame_info(navigationAction);
    g_assert_nonnull(sourceFrameInfo);
    g_assert_true(webkit_frame_info_is_main_frame(sourceFrameInfo));
    WebKitFrameInfo* targetFrameInfo = webkit_navigation_action_get_target_frame_info(navigationAction);
    g_assert_nonnull(targetFrameInfo);
    g_assert_true(webkit_frame_info_is_main_frame(targetFrameInfo));
    WebKitURIRequest* request = webkit_navigation_action_get_request(navigationAction);
    g_assert_cmpstr(webkit_uri_request_get_uri(request), ==, "http://webkitgtk.org/");

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->m_respondToPolicyDecisionAsynchronously = true;
    test->loadHtml("<html/>", "http://webkitgtk.org/");
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 3);

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->m_respondToPolicyDecisionAsynchronously = false;
    test->loadURI(kServer->getURIForPath("/redirect"));
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 4);

    decision = WEBKIT_NAVIGATION_POLICY_DECISION(test->m_previousPolicyDecision.get());
    navigationAction = webkit_navigation_policy_decision_get_navigation_action(decision);
    g_assert_true(webkit_navigation_action_is_redirect(navigationAction));
    g_assert_null(webkit_navigation_action_get_frame_name(navigationAction));
    request = webkit_navigation_action_get_request(navigationAction);
    ASSERT_CMP_CSTRING(webkit_uri_request_get_uri(request), ==, kServer->getURIForPath("/"));

    // If we are waiting until load completion, it will never complete if we ignore the
    // navigation. So we tell the main loop to quit sometime later.
    test->m_policyDecisionResponse = PolicyClientTest::Ignore;
    test->m_respondToPolicyDecisionAsynchronously = false;
    test->m_haltMainLoopAfterMakingDecision = true;
    test->loadHtml("<html/>", "http://webkitgtk.org/");
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 0);

    test->m_policyDecisionResponse = PolicyClientTest::Ignore;
    test->loadHtml("<html/>", "http://webkitgtk.org/");
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 0);
}

static void testNavigationPolicyWithIframe(PolicyClientTest* test, gconstpointer)
{
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION;

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->loadURI(kServer->getURIForPath("/iframe"));
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 3);

    WebKitNavigationPolicyDecision* decision = WEBKIT_NAVIGATION_POLICY_DECISION(test->m_previousPolicyDecision.get());
    WebKitNavigationAction* navigationAction = webkit_navigation_policy_decision_get_navigation_action(decision);
    WebKitFrameInfo* sourceFrameInfo = webkit_navigation_action_get_source_frame_info(navigationAction);
    g_assert_nonnull(sourceFrameInfo);
    g_assert_true(webkit_frame_info_is_main_frame(sourceFrameInfo));
    ASSERT_CMP_CSTRING(webkit_frame_info_get_uri(sourceFrameInfo), ==, kServer->getURIForPath("/iframe"));
    WebKitFrameInfo* targetFrameInfo = webkit_navigation_action_get_target_frame_info(navigationAction);
    g_assert_nonnull(targetFrameInfo);
    g_assert_false(webkit_frame_info_is_main_frame(targetFrameInfo));
    g_assert_false(webkit_frame_info_is_same_frame(sourceFrameInfo, targetFrameInfo));
    g_assert_true(webkit_frame_info_is_same_frame(sourceFrameInfo, sourceFrameInfo));

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->loadHtml("<html><body><iframe src='/iframe'></iframe></body></html>", kServer->getURIForPath("/").legacyCStringPointer());
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 3);

    decision = WEBKIT_NAVIGATION_POLICY_DECISION(test->m_previousPolicyDecision.get());
    navigationAction = webkit_navigation_policy_decision_get_navigation_action(decision);
    sourceFrameInfo = webkit_navigation_action_get_source_frame_info(navigationAction);
    g_assert_nonnull(sourceFrameInfo);
    g_assert_false(webkit_frame_info_is_main_frame(sourceFrameInfo));
    targetFrameInfo = webkit_navigation_action_get_target_frame_info(navigationAction);
    g_assert_nonnull(targetFrameInfo);
    g_assert_false(webkit_frame_info_is_main_frame(targetFrameInfo));
}

static void testNavigationPolicyWithIframeLink(PolicyClientTest* test, gconstpointer)
{
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION;

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->loadHtml("<html><body><iframe src='/iframe-link'></iframe></body></html>", kServer->getURIForPath("/").legacyCStringPointer());
    test->waitUntilLoadFinished();

    test->m_previousPolicyDecision = nullptr;
    test->runJavaScriptAndWaitUntilFinished("document.querySelector('iframe').contentDocument.getElementById('link').click();", nullptr);
    while (!test->m_previousPolicyDecision)
        g_main_context_iteration(nullptr, TRUE);

    WebKitNavigationPolicyDecision* decision = WEBKIT_NAVIGATION_POLICY_DECISION(test->m_previousPolicyDecision.get());
    WebKitNavigationAction* navigationAction = webkit_navigation_policy_decision_get_navigation_action(decision);
    g_assert_cmpint(webkit_navigation_action_get_navigation_type(navigationAction), ==, WEBKIT_NAVIGATION_TYPE_LINK_CLICKED);
    WebKitFrameInfo* sourceFrameInfo = webkit_navigation_action_get_source_frame_info(navigationAction);
    g_assert_nonnull(sourceFrameInfo);
    g_assert_false(webkit_frame_info_is_main_frame(sourceFrameInfo));
    ASSERT_CMP_CSTRING(webkit_frame_info_get_uri(sourceFrameInfo), ==, kServer->getURIForPath("/iframe-link"));

    g_autoptr(WebKitSecurityOrigin) origin = webkit_frame_info_get_security_origin(sourceFrameInfo);
    g_autoptr(WebKitSecurityOrigin) expectedOrigin = webkit_security_origin_new_for_uri(kServer->getURIForPath("/").legacyCStringPointer());
    GUniquePtr<char> originString(webkit_security_origin_to_string(origin));
    GUniquePtr<char> expectedOriginString(webkit_security_origin_to_string(expectedOrigin));
    g_assert_cmpstr(originString.get(), ==, expectedOriginString.get());

    WebKitFrameInfo* targetFrameInfo = webkit_navigation_action_get_target_frame_info(navigationAction);
    g_assert_nonnull(targetFrameInfo);
    g_assert_true(webkit_frame_info_is_same_frame(sourceFrameInfo, targetFrameInfo));
}

static void testResponsePolicy(PolicyClientTest* test, gconstpointer)
{
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_RESPONSE;

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->loadURI(kServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 3);
    g_assert_cmpint(test->m_loadEvents[0], ==, LoadTrackingTest::ProvisionalLoadStarted);
    g_assert_cmpint(test->m_loadEvents[1], ==, LoadTrackingTest::LoadCommitted);
    g_assert_cmpint(test->m_loadEvents[2], ==, LoadTrackingTest::LoadFinished);

    WebKitResponsePolicyDecision* decision = WEBKIT_RESPONSE_POLICY_DECISION(test->m_previousPolicyDecision.get());
    WebKitURIRequest* request = webkit_response_policy_decision_get_request(decision);
    g_assert_true(WEBKIT_IS_URI_REQUEST(request));
    ASSERT_CMP_CSTRING(webkit_uri_request_get_uri(request), ==, kServer->getURIForPath("/"));
    WebKitURIResponse* response = webkit_response_policy_decision_get_response(decision);
    g_assert_true(WEBKIT_IS_URI_RESPONSE(response));
    ASSERT_CMP_CSTRING(webkit_uri_response_get_uri(response), ==, kServer->getURIForPath("/"));
    g_assert_cmpint(webkit_web_view_can_show_mime_type(test->webView(), webkit_uri_response_get_mime_type(response)), ==,
        webkit_response_policy_decision_is_mime_type_supported(decision));
    g_assert_true(webkit_response_policy_decision_is_main_frame_main_resource(decision));

    test->m_respondToPolicyDecisionAsynchronously = true;
    test->loadURI(kServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    g_assert_cmpint(test->m_loadEvents.size(), ==, 3);
    g_assert_cmpint(test->m_loadEvents[0], ==, LoadTrackingTest::ProvisionalLoadStarted);
    g_assert_cmpint(test->m_loadEvents[1], ==, LoadTrackingTest::LoadCommitted);
    g_assert_cmpint(test->m_loadEvents[2], ==, LoadTrackingTest::LoadFinished);

    test->m_respondToPolicyDecisionAsynchronously = false;
    test->m_policyDecisionResponse = PolicyClientTest::Ignore;
    test->loadURI(kServer->getURIForPath("/"));
    test->waitUntilLoadFinished();

    g_assert_cmpint(test->m_loadEvents.size(), ==, 3);
    g_assert_cmpint(test->m_loadEvents[0], ==, LoadTrackingTest::ProvisionalLoadStarted);
    g_assert_cmpint(test->m_loadEvents[1], ==, LoadTrackingTest::ProvisionalLoadFailed);
    g_assert_cmpint(test->m_loadEvents[2], ==, LoadTrackingTest::LoadFinished);
}

struct CreateCallbackData {
    bool triedToOpenWindow;
    GMainLoop* mainLoop;
};

static WebKitWebView* createCallback(WebKitWebView* webView, WebKitNavigationAction*, CreateCallbackData* data)
{
    data->triedToOpenWindow = true;
    g_main_loop_quit(data->mainLoop);
    return 0;
}

static void testNewWindowPolicy(PolicyClientTest* test, gconstpointer)
{
    static const char* windowOpeningHTML =
        "<html><body>"
        "    <a id=\"link\" href=\"http://www.google.com\" target=\"_blank\">Link</a>"
        "    <script>"
        "        var event = document.createEvent('MouseEvents');"
        "        event.initEvent('click', true, false);"
        "        document.getElementById('link').dispatchEvent(event);"
        "    </script>"
        "</body></html>";
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION;
    webkit_settings_set_javascript_can_open_windows_automatically(webkit_web_view_get_settings(test->webView()), TRUE);

    CreateCallbackData data;
    data.triedToOpenWindow = false;
    data.mainLoop = test->m_mainLoop;

    g_signal_connect(test->webView(), "create", G_CALLBACK(createCallback), &data);
    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->loadHtml(windowOpeningHTML, "http://webkitgtk.org/");
    test->wait(1);
    g_assert_true(data.triedToOpenWindow);

    WebKitNavigationPolicyDecision* decision = WEBKIT_NAVIGATION_POLICY_DECISION(test->m_previousPolicyDecision.get());
    WebKitNavigationAction* navigationAction = webkit_navigation_policy_decision_get_navigation_action(decision);
    g_assert_cmpstr(webkit_navigation_action_get_frame_name(navigationAction), ==, "_blank");
    WebKitFrameInfo* targetFrameInfo = webkit_navigation_action_get_target_frame_info(navigationAction);
    g_assert_null(targetFrameInfo);

    // Using a short timeout is a bit ugly here, but it's hard to get around because if we block
    // the new window signal we cannot halt the main loop in the create callback. If we
    // halt the main loop in the policy decision, the create callback never executes.
    data.triedToOpenWindow = false;
    test->m_policyDecisionResponse = PolicyClientTest::Ignore;
    test->loadHtml(windowOpeningHTML, "http://webkitgtk.org/");
    test->wait(.2);
    g_assert_false(data.triedToOpenWindow);
}

static void serverCallback(SoupServer* server, SoupServerMessage* message, const char* path, GHashTable*, gpointer)
{
    if (soup_server_message_get_method(message) != SOUP_METHOD_GET) {
        soup_server_message_set_status(message, SOUP_STATUS_NOT_IMPLEMENTED, nullptr);
        return;
    }

    gLastRequestReceivedGPCHeader = !g_strcmp0(soup_message_headers_get_one(soup_server_message_get_request_headers(message), "Sec-GPC"), "1");

    if (g_str_equal(path, "/")) {
        static const char* responseString = "<html><body>Testing!</body></html>";
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        auto* responseBody = soup_server_message_get_response_body(message);
        soup_message_body_append(responseBody, SOUP_MEMORY_STATIC, responseString, strlen(responseString));
        soup_message_body_complete(responseBody);
    }
    if (g_str_equal(path, "/iframe")) {
        static const char* responseString = "<html><body><iframe src='/'></iframe></body></html>";
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        auto* responseBody = soup_server_message_get_response_body(message);
        soup_message_body_append(responseBody, SOUP_MEMORY_STATIC, responseString, strlen(responseString));
        soup_message_body_complete(responseBody);
    } else if (g_str_equal(path, "/iframe-link")) {
        static const char* responseString = "<html><body><a id='link' href='/'>Link</a></body></html>";
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        auto* responseBody = soup_server_message_get_response_body(message);
        soup_message_body_append(responseBody, SOUP_MEMORY_STATIC, responseString, strlen(responseString));
        soup_message_body_complete(responseBody);
    } else if (g_str_equal(path, "/redirect")) {
        soup_server_message_set_status(message, SOUP_STATUS_MOVED_PERMANENTLY, nullptr);
        soup_message_headers_append(soup_server_message_get_response_headers(message), "Location", "/");
    } else if (g_str_equal(path, "/echo-user-agent")) {
        const char* userAgent = soup_message_headers_get_one(soup_server_message_get_request_headers(message), "User-Agent");
        gLastRequestUserAgent.reset(g_strdup(userAgent ? userAgent : ""));
        GUniquePtr<char> responseString(g_strdup_printf("<html><body>%s</body></html>", gLastRequestUserAgent.get()));
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        auto* responseBody = soup_server_message_get_response_body(message);
        auto responseLength = strlen(responseString.get());
        soup_message_body_append(responseBody, SOUP_MEMORY_TAKE, responseString.release(), responseLength);
        soup_message_body_complete(responseBody);
    } else
        soup_server_message_set_status(message, SOUP_STATUS_NOT_FOUND, nullptr);
}

static void testAutoplayPolicy(PolicyClientTest* test, gconstpointer)
{
    // The web view must be realized for the video to start playback.
    test->showInWindow();

    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION;

    const char* resourceName = "autoplay-check.html";
    auto resourcePath = gBuildFilename(Test::getResourcesDir(Test::WebKit2Resources), resourceName);
    GUniquePtr<char> resourceURL(g_filename_to_uri(resourcePath.utf8(), nullptr, nullptr));

    g_assert_false(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_DENY));

    // Async test
    test->m_respondToPolicyDecisionAsynchronously = true;
    g_assert_false(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_DENY));
    test->m_respondToPolicyDecisionAsynchronously = false;
    g_assert_true(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_ALLOW));
    g_assert_false(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_ALLOW_WITHOUT_SOUND));

    // Now check dynamically updating the loader policies
    g_assert_false(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_DENY));
    // Check that JS can not side-step the active policy
    g_assert_false(test->runJSAndWaitForAutoPlayed("playVideo();"));

    // Silent audio track tests
    resourceName = "autoplay-no-audio-check.html";
    resourcePath = gBuildFilename(Test::getResourcesDir(Test::WebKit2Resources), resourceName);
    resourceURL.reset(g_filename_to_uri(resourcePath.utf8(), nullptr, nullptr));

    g_assert_false(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_DENY));
    g_assert_true(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_ALLOW));
    g_assert_true(test->loadURIAndWaitForAutoPlayed(resourceURL.get(), WEBKIT_AUTOPLAY_ALLOW_WITHOUT_SOUND));
}

static void testCustomUserAgentPolicy(PolicyClientTest* test, gconstpointer)
{
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION;

    static const char* kSiteYUserAgent = "MyLauncher/1.0 (custom UA for site Y)";
    static const char* kSiteZUserAgent = "MyLauncher/1.0 (different UA for site Z)";

    GRefPtr<WebKitWebsitePolicies> defaultPolicies = adoptGRef(webkit_website_policies_new());
    g_assert_null(webkit_website_policies_get_custom_user_agent(defaultPolicies.get()));

    // (1) Navigate with a per-navigation custom UA attached to the policy decision.
    test->m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("custom-user-agent", kSiteYUserAgent, nullptr));

    const char* customUserAgent = webkit_website_policies_get_custom_user_agent(test->m_websitePolicies.get());
    g_assert_cmpstr(customUserAgent, ==, kSiteYUserAgent);
    g_assert_true(webkit_website_policies_get_custom_user_agent(test->m_websitePolicies.get()) == customUserAgent);

    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;
    UTF8CString seenUserAgent = test->loadAndGetServerUserAgent(kServer->getURIForPath("/echo-user-agent"));

    ASSERT_CMP_CSTRING(seenUserAgent, ==, kSiteYUserAgent);

    GUniquePtr<char> navigatorUserAgent(WebViewTest::javascriptResultToCString(test->runJavaScriptAndWaitUntilFinished("navigator.userAgent", nullptr)));
    g_assert_cmpstr(navigatorUserAgent.get(), ==, kSiteYUserAgent);

    // (2) Reusing the SAME web view, navigate again WITHOUT policies: the override
    //     must not persist (the UA is bound to the navigation, not to the view).
    test->m_websitePolicies = nullptr;
    test->m_policyDecisionResponse = PolicyClientTest::Use;
    UTF8CString defaultUserAgent = test->loadAndGetServerUserAgent(kServer->getURIForPath("/echo-user-agent"));
    ASSERT_CMP_CSTRING(defaultUserAgent, !=, kSiteYUserAgent);
    g_assert_nonnull(g_strstr_len(defaultUserAgent.legacyCStringPointer(), -1, "AppleWebKit"));

    // (3) Navigate once more with a DIFFERENT custom UA: the new value is used.
    test->m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("custom-user-agent", kSiteZUserAgent, nullptr));
    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;
    UTF8CString secondSeenUserAgent = test->loadAndGetServerUserAgent(kServer->getURIForPath("/echo-user-agent"));
    ASSERT_CMP_CSTRING(secondSeenUserAgent, ==, kSiteZUserAgent);
}

static void setProxySettings(PolicyClientTest* test, WebKitNetworkProxyMode mode, WebKitNetworkProxySettings* proxySettings)
{
#if ENABLE(2022_GLIB_API)
    webkit_network_session_set_proxy_settings(test->m_networkSession.get(), mode, proxySettings);
#else
    auto* websiteDataManager = webkit_web_context_get_website_data_manager(test->m_webContext.get());
    webkit_website_data_manager_set_network_proxy_settings(websiteDataManager, mode, proxySettings);
#endif
}

static void testUpgradeToHTTPSPolicy(PolicyClientTest* test, gconstpointer)
{
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION;

    GRefPtr<WebKitWebsitePolicies> defaultPolicies = adoptGRef(webkit_website_policies_new());
    g_assert_cmpint(webkit_website_policies_get_upgrade_to_https_policy(defaultPolicies.get()), ==, WEBKIT_UPGRADE_TO_HTTPS_POLICY_KEEP_AS_REQUESTED);

    test->m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("upgrade-to-https-policy", WEBKIT_UPGRADE_TO_HTTPS_POLICY_AUTOMATIC_FALLBACK_TO_HTTP, nullptr));
    g_assert_cmpint(webkit_website_policies_get_upgrade_to_https_policy(test->m_websitePolicies.get()), ==, WEBKIT_UPGRADE_TO_HTTPS_POLICY_AUTOMATIC_FALLBACK_TO_HTTP);

    // Server listens on an IP address, which is never upgraded, so the load is
    // unaffected by the policy.
    auto serverURI = kServer->getURIForPath("/");
    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;
    test->loadURI(serverURI);
    test->waitUntilLoadFinished();
    g_assert_false(test->m_loadFailed);
    ASSERT_CMP_CSTRING(webkit_web_view_get_uri(test->m_webView.get()), ==, serverURI);
    g_assert_cmpint(std::ranges::count(test->m_loadEvents, LoadTrackingTest::ProvisionalLoadStarted), ==, 1);

    // Route http through server and https to a port nothing listens on, so that
    // the upgraded navigation fails and falls back to http.
    WebKitNetworkProxySettings* proxySettings = webkit_network_proxy_settings_new(nullptr, nullptr);
    webkit_network_proxy_settings_add_proxy_for_scheme(proxySettings, "http", makeUTF8CString(kServer->baseURL().string()).legacyCStringPointer());
    webkit_network_proxy_settings_add_proxy_for_scheme(proxySettings, "https", "http://127.0.0.1:1/");
    setProxySettings(test, WEBKIT_NETWORK_PROXY_MODE_CUSTOM, proxySettings);

    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;
    test->loadURI("http://site.example/");
    test->waitUntilLoadFinished();
    g_assert_false(test->m_loadFailed);
    g_assert_cmpstr(webkit_web_view_get_uri(test->m_webView.get()), ==, "http://site.example/");
    // The HTTPS attempt and the HTTP fallback are two separate provisional loads.
    g_assert_cmpint(std::ranges::count(test->m_loadEvents, LoadTrackingTest::ProvisionalLoadStarted), ==, 2);

    setProxySettings(test, WEBKIT_NETWORK_PROXY_MODE_NO_PROXY, nullptr);
    webkit_network_proxy_settings_free(proxySettings);

    // With ERROR_ON_FAILURE an HTTP navigation that cannot be upgraded fails
    // instead of loading over cleartext.
    test->m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("upgrade-to-https-policy", WEBKIT_UPGRADE_TO_HTTPS_POLICY_ERROR_ON_FAILURE, nullptr));
    g_assert_cmpint(webkit_website_policies_get_upgrade_to_https_policy(test->m_websitePolicies.get()), ==, WEBKIT_UPGRADE_TO_HTTPS_POLICY_ERROR_ON_FAILURE);

    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;
    test->loadURI(serverURI);
    test->waitUntilLoadFinished();
    g_assert_true(test->m_loadFailed);
    g_assert_error(test->m_error.get(), WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_HTTP_NAVIGATION_WITH_HTTPS_ONLY);
}

static void policySchemeRequestCallback(WebKitURISchemeRequest* request, gpointer)
{
    auto replyHTML = "<html><body>custom scheme</body></html>"_span;
    GRefPtr stream = gMemoryInputStreamNewFromStaticData(replyHTML);
    webkit_uri_scheme_request_finish(request, stream.get(), replyHTML.size(), "text/html");
}

static void testUpgradeToHTTPSPolicySecureSchemes(PolicyClientTest* test, gconstpointer)
{
    // ERROR_ON_FAILURE rejects any scheme that is not registered as secure, not
    // just cleartext HTTP.
    test->m_policyDecisionTypeFilter = WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION;
    test->m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("upgrade-to-https-policy", WEBKIT_UPGRADE_TO_HTTPS_POLICY_ERROR_ON_FAILURE, nullptr));

    webkit_web_context_register_uri_scheme(test->m_webContext.get(), "policyscheme", policySchemeRequestCallback, nullptr, nullptr);

    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;
    test->loadURI("policyscheme:index.html");
    test->waitUntilLoadFinished();
    g_assert_true(test->m_loadFailed);
    g_assert_error(test->m_error.get(), WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_HTTP_NAVIGATION_WITH_HTTPS_ONLY);

    // Once registered as secure the same navigation is allowed.
    webkit_security_manager_register_uri_scheme_as_secure(webkit_web_context_get_security_manager(test->m_webContext.get()), "policyscheme");

    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;
    test->loadURI("policyscheme:index.html");
    test->waitUntilLoadFinished();
    g_assert_false(test->m_loadFailed);
    g_assert_cmpstr(webkit_web_view_get_uri(test->m_webView.get()), ==, "policyscheme:index.html");
}

static void testHTTPSByDefaultSetting(PolicyClientTest* test, gconstpointer)
{
    // The global HTTPS-by-default feature upgrades every navigation, independently
    // of any website policies.
    WebKitFeatureList* features = webkit_settings_get_experimental_features();
    WebKitFeature* httpsByDefault = webkit_feature_list_find(features, "HTTPSByDefault");
    g_assert_nonnull(httpsByDefault);
    webkit_settings_set_feature_enabled(webkit_web_view_get_settings(test->m_webView.get()), httpsByDefault, TRUE);

    WebKitNetworkProxySettings* proxySettings = webkit_network_proxy_settings_new(nullptr, nullptr);
    webkit_network_proxy_settings_add_proxy_for_scheme(proxySettings, "http", makeUTF8CString(kServer->baseURL().string()).legacyCStringPointer());
    webkit_network_proxy_settings_add_proxy_for_scheme(proxySettings, "https", "http://127.0.0.1:1/");
    setProxySettings(test, WEBKIT_NETWORK_PROXY_MODE_CUSTOM, proxySettings);

    test->m_policyDecisionResponse = PolicyClientTest::Use;
    test->loadURI("http://site.example/");
    test->waitUntilLoadFinished();
    g_assert_false(test->m_loadFailed);
    g_assert_cmpstr(webkit_web_view_get_uri(test->m_webView.get()), ==, "http://site.example/");
    g_assert_cmpint(std::ranges::count(test->m_loadEvents, LoadTrackingTest::ProvisionalLoadStarted), ==, 2);

    setProxySettings(test, WEBKIT_NETWORK_PROXY_MODE_NO_PROXY, nullptr);
    webkit_network_proxy_settings_free(proxySettings);
    webkit_settings_set_feature_enabled(webkit_web_view_get_settings(test->m_webView.get()), httpsByDefault, FALSE);
    webkit_feature_list_unref(features);
}

static void testGPCDefaultPolicy(PolicyClientTest* test, gconstpointer)
{
    GRefPtr defaultPolicies = adoptGRef(webkit_website_policies_new());
    g_assert_cmpint(WEBKIT_GLOBAL_PRIVACY_CONTROL_POLICY_UNSET, ==, webkit_website_policies_get_global_privacy_control(defaultPolicies.get()));

    // No custom policies.
    test->loadURI(kServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    GRefPtr value = test->runJavaScriptAndWaitUntilFinished("String(navigator.globalPrivacyControl)", -1, nullptr);
    GUniquePtr<char> valueString(WebViewTest::javascriptResultToCString(value.get()));
    g_assert_cmpstr(valueString.get(), ==, "undefined");
    g_assert_false(gLastRequestReceivedGPCHeader);
}

static void testGPCCustomPolicies(PolicyClientTest* test, gconstpointer)
{
    test->m_policyDecisionResponse = PolicyClientTest::UseWithPolicy;

    // Custom policies with default settings.
    test->m_websitePolicies = adoptGRef(webkit_website_policies_new());
    g_assert_cmpint(WEBKIT_GLOBAL_PRIVACY_CONTROL_POLICY_UNSET, ==, webkit_website_policies_get_global_privacy_control(test->m_websitePolicies.get()));

    test->loadURI(kServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    GRefPtr value = test->runJavaScriptAndWaitUntilFinished("String(navigator.globalPrivacyControl)", -1, nullptr);
    GUniquePtr<char> valueString(WebViewTest::javascriptResultToCString(value.get()));
    g_assert_cmpstr(valueString.get(), ==, "undefined");
    g_assert_false(gLastRequestReceivedGPCHeader);

    // Custom policies with GPC enabled.
    test->m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("global-privacy-control", WEBKIT_GLOBAL_PRIVACY_CONTROL_POLICY_ENABLED, nullptr));
    g_assert_cmpint(WEBKIT_GLOBAL_PRIVACY_CONTROL_POLICY_ENABLED, ==, webkit_website_policies_get_global_privacy_control(test->m_websitePolicies.get()));

    test->loadURI(kServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    value = test->runJavaScriptAndWaitUntilFinished("String(navigator.globalPrivacyControl)", -1, nullptr);
    valueString.reset(WebViewTest::javascriptResultToCString(value.get()));
    g_assert_cmpstr(valueString.get(), ==, "true");
    g_assert_true(gLastRequestReceivedGPCHeader);

    // Custom policies with GPC explicitly disabled.
    test->m_websitePolicies = adoptGRef(webkit_website_policies_new_with_policies("global-privacy-control", WEBKIT_GLOBAL_PRIVACY_CONTROL_POLICY_DISABLED, nullptr));
    g_assert_cmpint(WEBKIT_GLOBAL_PRIVACY_CONTROL_POLICY_DISABLED, ==, webkit_website_policies_get_global_privacy_control(test->m_websitePolicies.get()));

    test->loadURI(kServer->getURIForPath("/"));
    test->waitUntilLoadFinished();
    value = test->runJavaScriptAndWaitUntilFinished("String(navigator.globalPrivacyControl)", -1, nullptr);
    valueString.reset(WebViewTest::javascriptResultToCString(value.get()));
    g_assert_cmpstr(valueString.get(), ==, "false");
    g_assert_false(gLastRequestReceivedGPCHeader);
}

void beforeAll()
{
    kServer = new WebKitTestServer();
    kServer->run(serverCallback);

    PolicyClientTest::add("WebKitPolicyClient", "navigation-policy", testNavigationPolicy);
    PolicyClientTest::add("WebKitPolicyClient", "navigation-policy-iframe", testNavigationPolicyWithIframe);
    PolicyClientTest::add("WebKitPolicyClient", "navigation-policy-iframe-link", testNavigationPolicyWithIframeLink);
    PolicyClientTest::add("WebKitPolicyClient", "response-policy", testResponsePolicy);
    PolicyClientTest::add("WebKitPolicyClient", "autoplay-policy", testAutoplayPolicy);
    PolicyClientTest::add("WebKitPolicyClient", "custom-user-agent-policy", testCustomUserAgentPolicy);
    PolicyClientTest::add("WebKitPolicyClient", "upgrade-to-https-policy", testUpgradeToHTTPSPolicy);
    PolicyClientTest::add("WebKitPolicyClient", "upgrade-to-https-policy-secure-schemes", testUpgradeToHTTPSPolicySecureSchemes);
    PolicyClientTest::add("WebKitPolicyClient", "https-by-default-setting", testHTTPSByDefaultSetting);
    PolicyClientTest::add("WebKitPolicyClient", "gpc-default-policy", testGPCDefaultPolicy);
    PolicyClientTest::add("WebKitPolicyClient", "gpc-custom-policies", testGPCCustomPolicies);
    // WARNING: This test must come last, it uses racey constructs that
    // interfere nondeterminisically with any test running after it.
    // https://bugs.webkit.org/show_bug.cgi?id=213190
    PolicyClientTest::add("WebKitPolicyClient", "new-window-policy", testNewWindowPolicy);
}

void afterAll()
{
    delete kServer;
}
