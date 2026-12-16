/*
 * Copyright (C) 2017 Igalia S.L.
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

#include "TestMain.h"
#include "WebKitTestServer.h"
#include <gio/gio.h>
#if ENABLE(WEBDRIVER_BIDI) && OS(LINUX)
#include <signal.h>
#include <unistd.h>
#endif
#include <wtf/Function.h>
#include <wtf/JSONValues.h>
#include <wtf/UUID.h>
#if ENABLE(WEBDRIVER_BIDI)
#include <wtf/URL.h>
#endif
#include <wtf/glib/GLibExtras.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/glib/SocketConnection.h>
#include <wtf/text/MakeString.h>
#if ENABLE(WEBDRIVER_BIDI) && OS(LINUX)
#include <wtf/text/StringToIntegerConversion.h>
#endif
#include <wtf/text/StringBuilder.h>
#include <wtf/text/UTF8CStringView.h>

static WebKitTestServer* kServer;

#if ENABLE(WEBDRIVER_BIDI) && OS(LINUX)
static void enableSiteIsolation(WebKitWebView* webView)
{
    auto* allFeatures = webkit_settings_get_all_features();
    auto* siteIsolationFeature = webkit_feature_list_find(allFeatures, "SiteIsolation");
    g_assert_nonnull(siteIsolationFeature);
    webkit_settings_set_feature_enabled(webkit_web_view_get_settings(webView), siteIsolationFeature, TRUE);
    webkit_feature_list_unref(allFeatures);
}
#endif

class AutomationTest: public Test {
public:
    MAKE_GLIB_TEST_FIXTURE(AutomationTest);

    static const SocketConnection::MessageHandlers s_messageHandlers;

    AutomationTest()
        : m_mainLoop(adoptGRef(g_main_loop_new(nullptr, TRUE)))
    {
        GRefPtr<GSocketClient> socketClient = adoptGRef(g_socket_client_new());
        g_socket_client_connect_to_host_async(socketClient.get(), "127.0.0.1:2229", 0, nullptr, [](GObject* client, GAsyncResult* result, gpointer userData) {
            GRefPtr<GSocketConnection> connection = adoptGRef(g_socket_client_connect_to_host_finish(G_SOCKET_CLIENT(client), result, nullptr));
            static_cast<AutomationTest*>(userData)->setConnection(SocketConnection::create(WTF::move(connection), s_messageHandlers, userData));
        }, this);
        g_main_loop_run(m_mainLoop.get());
    }

    ~AutomationTest()
    {
        if (m_connection)
            m_connection->close();
    }

    struct Target {
        Target() = default;
        Target(guint64 id, UTF8CString&& name, bool isPaired)
            : id(id)
            , name(WTF::move(name))
            , isPaired(isPaired)
        {
        }

        guint64 id { 0 };
        UTF8CString name;
        bool isPaired { false };
    };

    void setConnection(Ref<SocketConnection>&& connection)
    {
        m_connection = WTF::move(connection);
        g_main_loop_quit(m_mainLoop.get());
    }

    void setTarget(guint64 connectionID, Target&& target)
    {
        bool newConnection = !m_connectionID;
        bool wasPaired = m_target.isPaired;
        m_connectionID = connectionID;
        m_target = WTF::move(target);
        if (newConnection || (!wasPaired && m_target.isPaired))
            g_main_loop_quit(m_mainLoop.get());
    }

    void receivedMessage(guint64 connectionID, guint64 targetID, const char* message)
    {
        g_assert_cmpuint(connectionID, ==, m_connectionID);
        g_assert_cmpuint(targetID, ==, m_target.id);
#if ENABLE(WEBDRIVER_BIDI)
        auto transportValue = JSON::Value::parseJSON(String::fromUTF8(message));
        auto transportMessage = transportValue ? transportValue->asObject() : nullptr;
        if (transportMessage && transportMessage->getString("method"_s) == "Automation.bidiMessageSent"_s) {
            if (auto parameters = transportMessage->getObject("params"_s)) {
                auto bidiValue = JSON::Value::parseJSON(parameters->getString("message"_s));
                if (auto bidiMessage = bidiValue ? bidiValue->asObject() : nullptr)
                    m_bidiMessages.append(bidiMessage.releaseNonNull());
            }
        }
#endif
        m_message = UTF8CString::unsafeFromUTF8(message);
        m_messages.append(String::fromUTF8(message));
        g_main_loop_quit(m_mainLoop.get());
    }

    // Runs the main loop until the condition holds, collecting every message received meanwhile in m_messages.
    // Fails the test if that takes longer than the overall timeout.
    void waitUntil(NOESCAPE const Function<bool()>& condition)
    {
        static constexpr gint64 timeoutInMicroseconds = 30 * G_USEC_PER_SEC;
        gint64 deadline = g_get_monotonic_time() + timeoutInMicroseconds;
        // Wake the loop up regularly: not everything the conditions observe arrives as a message.
        auto tickID = g_timeout_add(20, [](gpointer userData) -> gboolean {
            g_main_loop_quit(static_cast<GMainLoop*>(userData));
            return G_SOURCE_CONTINUE;
        }, m_mainLoop.get());
        while (!condition()) {
            g_assert_cmpint(g_get_monotonic_time(), <, deadline);
            g_main_loop_run(m_mainLoop.get());
        }
        g_source_remove(tickID);
    }

    RefPtr<JSON::Object> responseForCommand(long commandID) const
    {
        for (auto& message : m_messages) {
            auto value = JSON::Value::parseJSON(message);
            auto object = value ? value->asObject() : nullptr;
            if (object && object->getInteger("id"_s) == commandID)
                return object;
        }
        return nullptr;
    }

    long sendNavigateCommand(const String& pageHandle, const String& url, ASCIILiteral pageLoadStrategy = "Normal"_s)
    {
        // The page load timeout bounds the checks should a command never complete.
        return sendCommandToBackend("navigateBrowsingContext"_s, makeString("{\"handle\":\""_s, pageHandle, "\",\"url\":\""_s, url, "\",\"pageLoadStrategy\":\""_s, pageLoadStrategy, "\",\"pageLoadTimeout\":10000}"_s));
    }

    RefPtr<JSON::Object> waitForResponse(long commandID)
    {
        RefPtr<JSON::Object> response;
        waitUntil([&] {
            response = responseForCommand(commandID);
            return !!response;
        });
        return response;
    }

    RefPtr<JSON::Object> navigateAndWaitForResponse(const String& pageHandle, const UTF8CString& url)
    {
        return waitForResponse(sendNavigateCommand(pageHandle, String::fromUTF8(url.span())));
    }

    long sendCommandToBackend(const String& command, const String& parameters = String())
    {
        static long sequenceID = 0;
        StringBuilder messageBuilder;
        messageBuilder.append("{\"id\":"_s, ++sequenceID, ",\"method\":\"Automation."_s, command, '"');
        if (!parameters.isNull())
            messageBuilder.append(",\"params\":"_s, parameters);
        messageBuilder.append('}');
        m_connection->sendMessage("SendMessageToBackend"_s, gVariantNew("(tts)", m_connectionID, m_target.id, makeUTF8CString(messageBuilder.toString())));
        return sequenceID;
    }

#if ENABLE(WEBDRIVER_BIDI)
    String browsingContextHandleFromLastResponse() const
    {
        auto responseValue = JSON::Value::parseJSON(String::fromUTF8(m_message.span()));
        g_assert_true(!!responseValue);
        auto response = responseValue->asObject();
        g_assert_true(!!response);
        auto result = response->getObject("result"_s);
        g_assert_true(!!result);
        auto browsingContext = result->getString("handle"_s);
        g_assert_false(browsingContext.isEmpty());
        return browsingContext;
    }

    void runAndWaitUntilLoadFinished(WebKitWebView* webView, NOESCAPE const Function<void()>& operation)
    {
        m_loadFinished = false;
        auto loadChangedHandler = g_signal_connect(webView, "load-changed", G_CALLBACK(+[](WebKitWebView*, WebKitLoadEvent loadEvent, AutomationTest* test) {
            if (loadEvent != WEBKIT_LOAD_FINISHED)
                return;
            test->m_loadFinished = true;
            g_main_loop_quit(test->m_mainLoop.get());
        }), this);

        operation();
        while (!m_loadFinished)
            g_main_loop_run(m_mainLoop.get());
        g_signal_handler_disconnect(webView, loadChangedHandler);
    }

    void loadURIAndWait(WebKitWebView* webView, const char* uri)
    {
        runAndWaitUntilLoadFinished(webView, [&] {
            webkit_web_view_load_uri(webView, uri);
        });
    }

    void goBackAndWait(WebKitWebView* webView)
    {
        runAndWaitUntilLoadFinished(webView, [&] {
            webkit_web_view_go_back(webView);
        });
    }

    Vector<Ref<JSON::Object>> bidiEvents(ASCIILiteral method) const
    {
        Vector<Ref<JSON::Object>> events;
        for (auto& message : m_bidiMessages) {
            if (message->getString("method"_s) != method)
                continue;
            if (auto parameters = message->getObject("params"_s))
                events.append(parameters.releaseNonNull());
        }
        return events;
    }

    void sendBidiCommand(int commandIdentifier, const String& method, Ref<JSON::Object>&& parameters)
    {
        auto command = JSON::Object::create();
        command->setInteger("id"_s, commandIdentifier);
        command->setString("method"_s, method);
        command->setObject("params"_s, WTF::move(parameters));

        auto automationParameters = JSON::Object::create();
        automationParameters->setString("message"_s, command->toJSONString());
        sendCommandToBackend("processBidiMessage"_s, automationParameters->toJSONString());
    }

    Ref<JSON::Object> sendBidiCommandAndWait(int commandIdentifier, const String& method, Ref<JSON::Object>&& parameters)
    {
        sendBidiCommand(commandIdentifier, method, WTF::move(parameters));

        auto response = waitForBidiMessage([commandIdentifier](const JSON::Object& message) {
            auto responseIdentifier = message.getInteger("id"_s);
            return responseIdentifier && *responseIdentifier == commandIdentifier;
        });
        g_assert_true(!!response);
        g_assert_true(response->getString("type"_s) == "success"_s);
        return response.releaseNonNull();
    }

    template<typename Predicate>
    RefPtr<JSON::Object> takeBidiMessage(Predicate&& predicate)
    {
        for (size_t index = 0; index < m_bidiMessages.size(); ++index) {
            if (!predicate(m_bidiMessages[index].get()))
                continue;
            auto message = m_bidiMessages[index].copyRef();
            m_bidiMessages.removeAt(index);
            return message;
        }
        return nullptr;
    }

    template<typename Predicate>
    RefPtr<JSON::Object> waitForBidiMessage(Predicate&& predicate)
    {
        struct WaitState {
            GMainLoop* mainLoop;
            bool timedOut { false };
        } waitState { m_mainLoop.get() };
        auto timeoutID = g_timeout_add_seconds(10, [](gpointer userData) -> gboolean {
            auto& waitState = *static_cast<WaitState*>(userData);
            waitState.timedOut = true;
            g_main_loop_quit(waitState.mainLoop);
            return G_SOURCE_REMOVE;
        }, &waitState);

        while (!waitState.timedOut) {
            if (auto message = takeBidiMessage(predicate)) {
                g_source_remove(timeoutID);
                return message;
            }
            g_main_loop_run(m_mainLoop.get());
        }

        for (auto& message : m_bidiMessages) {
            auto serializedMessage = makeUTF8CString(message->toJSONString());
            g_test_message("Unmatched BiDi message: %s", serializedMessage.legacyCStringPointer());
        }
        return nullptr;
    }
#endif

    static WebKitWebView* createWebViewCallback(WebKitAutomationSession* session, AutomationTest* test)
    {
        test->m_createWebViewWasCalled = true;
        return test->m_webViewForAutomation;
    }

    static WebKitWebView* createWebViewInWindowCallback(WebKitAutomationSession* session, AutomationTest* test)
    {
        test->m_createWebViewInWindowWasCalled = true;
        return test->m_webViewForAutomation;
    }

    static WebKitWebView* createWebViewInTabCallback(WebKitAutomationSession* session, AutomationTest* test)
    {
        test->m_createWebViewInTabWasCalled = true;
        return test->m_webViewForAutomation;
    }

    void automationStarted(WebKitAutomationSession* session)
    {
        m_session = session;
        assertObjectIsDeletedWhenTestFinishes(G_OBJECT(m_session));
        g_assert_null(webkit_automation_session_get_application_info(session));
        WebKitApplicationInfo* info = webkit_application_info_new();
        webkit_application_info_set_name(info, "AutomationTestBrowser");
        webkit_application_info_set_version(info, WEBKIT_MAJOR_VERSION, WEBKIT_MINOR_VERSION, WEBKIT_MICRO_VERSION);
        webkit_automation_session_set_application_info(session, info);
        webkit_application_info_unref(info);
        g_assert_true(webkit_automation_session_get_application_info(session) == info);
    }

    static void automationStartedCallback(WebKitWebContext* webContext, WebKitAutomationSession* session, AutomationTest* test)
    {
        g_assert_true(webContext == test->m_webContext.get());
        g_assert_true(WEBKIT_IS_AUTOMATION_SESSION(session));
        test->automationStarted(session);
    }

    static GUniquePtr<char> toVersionString(unsigned major, unsigned minor, unsigned micro)
    {
        if (!micro && !minor)
            return GUniquePtr<char>(g_strdup_printf("%u", major));

        if (!micro)
            return GUniquePtr<char>(g_strdup_printf("%u.%u", major, minor));

        return GUniquePtr<char>(g_strdup_printf("%u.%u.%u", major, minor, micro));
    }

    void didStartAutomationSession(GVariant* capabilities)
    {
        if (!m_session)
            return;

        g_assert_nonnull(capabilities);
        const char* browserName;
        const char* browserVersion;
        g_variant_get(capabilities, "(&s&s)", &browserName, &browserVersion);
        g_assert_cmpstr(browserName, ==, "AutomationTestBrowser");
        GUniquePtr<char> versionString = toVersionString(WEBKIT_MAJOR_VERSION, WEBKIT_MINOR_VERSION, WEBKIT_MICRO_VERSION);
        g_assert_cmpstr(browserVersion, ==, versionString.get());
    }

    WebKitAutomationSession* requestSession(UTF8CStringView sessionID)
    {
        auto signalID = g_signal_connect(m_webContext.get(), "automation-started", G_CALLBACK(automationStartedCallback), this);
        m_connection->sendMessage("StartAutomationSession"_s, gVariantNew("(sa{sv})", sessionID, nullptr));
        auto timeoutID = g_timeout_add(1000, [](gpointer userData) -> gboolean {
            g_main_loop_quit(static_cast<GMainLoop*>(userData));
            return G_SOURCE_REMOVE;
        }, m_mainLoop.get());
        g_main_loop_run(m_mainLoop.get());
        if (!m_connectionID)
            m_session = nullptr;
        if (m_session && m_connectionID)
            g_source_remove(timeoutID);
        g_signal_handler_disconnect(m_webContext.get(), signalID);
        return m_session;
    }

    void setupIfNeeded()
    {
        if (m_target.isPaired)
            return;
        g_assert_cmpuint(m_target.id, !=, 0);
        m_connection->sendMessage("Setup"_s, g_variant_new("(tt)", m_connectionID, m_target.id));
        g_main_loop_run(m_mainLoop.get());
        g_assert_true(m_target.isPaired);
    }

    bool createTopLevelBrowsingContext(WebKitWebView* webView)
    {
        setupIfNeeded();
        m_webViewForAutomation = webView;
        m_createWebViewWasCalled = false;
        m_message = { };
        auto signalID = g_signal_connect(m_session, "create-web-view", G_CALLBACK(createWebViewCallback), this);
        sendCommandToBackend("createBrowsingContext"_s);
        g_main_loop_run(m_mainLoop.get());
        g_signal_handler_disconnect(m_session, signalID);
        g_assert_true(m_createWebViewWasCalled);
        g_assert_false(m_message.isNull());
        m_webViewForAutomation = nullptr;

        if (contains(m_message.span(), u8"The remote session failed to create a new browsing context"_span))
            return false;
        if (contains(m_message.span(), u8"handle"_span))
            return true;
        return false;
    }

    bool createNewWindow(WebKitWebView* webView)
    {
        m_webViewForAutomation = webView;
        m_createWebViewInWindowWasCalled = false;
        m_message = { };
        auto signalID = g_signal_connect(m_session, "create-web-view::window", G_CALLBACK(createWebViewInWindowCallback), this);
        sendCommandToBackend("createBrowsingContext"_s, "{\"presentationHint\":\"Window\"}"_s);
        g_main_loop_run(m_mainLoop.get());
        g_signal_handler_disconnect(m_session, signalID);
        g_assert_true(m_createWebViewInWindowWasCalled);
        g_assert_false(m_message.isNull());
        m_webViewForAutomation = nullptr;

        if (contains(m_message.span(), u8"\"presentation\":\"Window\""_span))
            return true;
        return false;
    }

    bool createNewTab(WebKitWebView* webView)
    {
        m_webViewForAutomation = webView;
        m_createWebViewInTabWasCalled = false;
        m_message = { };
        auto signalID = g_signal_connect(m_session, "create-web-view::tab", G_CALLBACK(createWebViewInTabCallback), this);
        sendCommandToBackend("createBrowsingContext"_s, "{\"presentationHint\":\"Tab\"}"_s);
        g_main_loop_run(m_mainLoop.get());
        g_signal_handler_disconnect(m_session, signalID);
        g_assert_true(m_createWebViewInTabWasCalled);
        g_assert_false(m_message.isNull());
        m_webViewForAutomation = nullptr;

        if (contains(m_message.span(), u8"\"presentation\":\"Tab\""_span))
            return true;
        return false;
    }

    GRefPtr<GMainLoop> m_mainLoop;
    RefPtr<SocketConnection> m_connection;
    WebKitAutomationSession* m_session;
    guint64 m_connectionID { 0 };
    Target m_target;

    WebKitWebView* m_webViewForAutomation { nullptr };
    bool m_createWebViewWasCalled { false };
    bool m_createWebViewInWindowWasCalled { false };
    bool m_createWebViewInTabWasCalled { false };
    UTF8CString m_message;
    Vector<String> m_messages;
#if ENABLE(WEBDRIVER_BIDI)
    bool m_loadFinished { false };
    Vector<Ref<JSON::Object>> m_bidiMessages;
#endif
};

const SocketConnection::MessageHandlers AutomationTest::s_messageHandlers = {
    { "DidClose"_s, std::pair<ASCIICString, SocketConnection::MessageCallback> { { },
        [](SocketConnection&, GVariant*, gpointer userData) {
            auto& test = *static_cast<AutomationTest*>(userData);
            test.m_connection = nullptr;
        }}
    },
    { "DidStartAutomationSession"_s, std::pair<ASCIICString, SocketConnection::MessageCallback> { "(ss)"_s,
        [](SocketConnection&, GVariant* parameters, gpointer userData) {
            auto& test = *static_cast<AutomationTest*>(userData);
            test.didStartAutomationSession(parameters);
        }}
    },
    { "SetTargetList"_s, std::pair<ASCIICString, SocketConnection::MessageCallback> { "(ta(tsssb))"_s,
        [](SocketConnection&, GVariant* parameters, gpointer userData) {
            auto& test = *static_cast<AutomationTest*>(userData);
            guint64 connectionID;
            GUniqueOutPtr<GVariantIter> iter;
            g_variant_get(parameters, "(ta(tsssb))", &connectionID, &iter.outPtr());
            guint64 targetID;
            const char* type;
            const char* name;
            const char* dummy;
            gboolean isPaired;
            while (g_variant_iter_loop(iter.get(), "(t&s&s&sb)", &targetID, &type, &name, &dummy, &isPaired)) {
                if (!g_strcmp0(type, "Automation")) {
                    test.setTarget(connectionID, Target(targetID, UTF8CString::unsafeFromUTF8(name), isPaired));
                    break;
                }
            }
        }}
    },
    { "SendMessageToFrontend"_s, std::pair<ASCIICString, SocketConnection::MessageCallback> { "(tts)"_s,
        [](SocketConnection&, GVariant* parameters, gpointer userData) {
            auto& test = *static_cast<AutomationTest*>(userData);
            guint64 connectionID, targetID;
            const char* message;
            g_variant_get(parameters, "(tt&s)", &connectionID, &targetID, &message);
            test.receivedMessage(connectionID, targetID, message);
        }}
    }
};

static bool s_slowScriptWasServed;
static bool s_stalledLoadWasRequested;
static GRefPtr<SoupServerMessage> s_heldReplacementRequest;

// Answers the /slow-replacement request the server has been holding.
static void serveHeldReplacement()
{
    auto message = std::exchange(s_heldReplacementRequest, nullptr);
    g_assert_nonnull(message.get());
    soup_server_message_set_status(message.get(), SOUP_STATUS_OK, nullptr);
    soup_message_headers_set_content_type(soup_server_message_get_response_headers(message.get()), "text/html", nullptr);
    auto* responseBody = soup_server_message_get_response_body(message.get());
    static const char* html = "<p>replacement</p>";
    soup_message_body_append(responseBody, SOUP_MEMORY_STATIC, html, strlen(html));
    soup_message_body_complete(responseBody);
    soup_server_unpause_message(kServer->soupServer(), message.get());
}
static GRefPtr<WebKitPolicyDecision> s_heldPolicyDecision;

// Keeps the navigation policy decision of a request for /held without deciding it, so that the navigation stays
// in its policy check until something else ends it.
static gboolean holdPolicyDecisionForHeldRequest(WebKitWebView*, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer)
{
    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION)
        return FALSE;
    auto* request = webkit_navigation_action_get_request(webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision)));
    if (!g_str_has_suffix(webkit_uri_request_get_uri(request), "/held"))
        return FALSE;
    s_heldPolicyDecision = decision;
    return TRUE;
}
// A port nothing listens on, for navigations that must fail: a blocked port would be refused before any load starts.
static guint16 s_unreachablePort;

// Only one automation session can be established per test process, so this runs inside the session of
// testAutomationSessionRequestSession() instead of being a test of its own.
static void checkNavigationCommandsAwaitTheirOwnNavigation(AutomationTest* test)
{
    // A browser usually starts a load in the view it hands to the session, which is still in flight when the
    // first navigate command arrives. This one is never answered, so only a mistake can end the wait with it.
    // The server has received its request before the command is sent, so the load is provisional by then.
    auto webView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    s_stalledLoadWasRequested = false;
    webkit_web_view_load_uri(webView.get(), kServer->getURIForPath("/stall").legacyCStringPointer());
    test->waitUntil([&] {
        return s_stalledLoadWasRequested;
    });
    g_assert_true(test->createTopLevelBrowsingContext(webView.get()));
    auto createResponse = JSON::Value::parseJSON(String::fromUTF8(test->m_message.span()));
    g_assert_nonnull(createResponse.get());
    auto createResult = createResponse->asObject()->getObject("result"_s);
    g_assert_nonnull(createResult.get());
    String pageHandle = createResult->getString("handle"_s);
    g_assert_false(pageHandle.isEmpty());

    // The command completes once the navigation it started has loaded, not when the earlier load ends.
    auto targetURI = kServer->getURIForPath("/target");
    auto response = test->navigateAndWaitForResponse(pageHandle, targetURI);
    g_assert_nonnull(response->getObject("result"_s).get());
    g_assert_false(webkit_web_view_is_loading(webView.get()));
    ASSERT_CMP_CSTRING(webkit_web_view_get_uri(webView.get()), ==, targetURI);

    // A same-document navigation that a script of the loading document performs does not complete the command
    // either: it is reported without a navigation, and the load the command waits for is still in progress.
    auto fragmentURI = kServer->getURIForPath("/fragment-while-loading");
    response = test->navigateAndWaitForResponse(pageHandle, fragmentURI);
    g_assert_nonnull(response->getObject("result"_s).get());
    g_assert_false(webkit_web_view_is_loading(webView.get()));
    ASSERT_CMP_CSTRING(webkit_web_view_get_uri(webView.get()), ==, makeUTF8CString(makeString(String::fromUTF8(fragmentURI.span()), "#changed"_s)));

    // A navigation the page starts while the awaited one still awaits its policy decision cancels that
    // decision: the awaited navigation is destroyed without reporting anything. The command completes with the
    // load of the navigation that replaced it, not before.
    s_heldPolicyDecision = nullptr;
    auto policySignalID = g_signal_connect(webView.get(), "decide-policy", G_CALLBACK(holdPolicyDecisionForHeldRequest), nullptr);
    auto heldCommandID = test->sendNavigateCommand(pageHandle, String::fromUTF8(kServer->getURIForPath("/held").span()));
    test->waitUntil([&] {
        return !!s_heldPolicyDecision;
    });
    auto replacementURI = kServer->getURIForPath("/replacement");
    webkit_web_view_evaluate_javascript(webView.get(), makeUTF8CString(makeString("location.href = '"_s, String::fromUTF8(replacementURI.span()), '\'')).legacyCStringPointer(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    response = test->waitForResponse(heldCommandID);
    g_assert_nonnull(response->getObject("result"_s).get());
    g_assert_false(webkit_web_view_is_loading(webView.get()));
    ASSERT_CMP_CSTRING(webkit_web_view_get_uri(webView.get()), ==, replacementURI);

    // While the replacement is still loading, a same-document navigation of the old document is not the end of
    // the command: that is still the replacement's load. The server holds the replacement's response; its
    // request means the replacement has passed its policy check, which cancelled the held one.
    s_heldPolicyDecision = nullptr;
    heldCommandID = test->sendNavigateCommand(pageHandle, String::fromUTF8(kServer->getURIForPath("/held").span()));
    test->waitUntil([&] {
        return !!s_heldPolicyDecision;
    });
    auto slowReplacementURI = kServer->getURIForPath("/slow-replacement");
    webkit_web_view_evaluate_javascript(webView.get(), makeUTF8CString(makeString("location.href = '"_s, String::fromUTF8(slowReplacementURI.span()), '\'')).legacyCStringPointer(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    test->waitUntil([&] {
        return !!s_heldReplacementRequest;
    });
    // The script's result follows the notification its history change sends, so the session has seen that by
    // the time the script is done; a command sent then is answered after any response the change produced.
    bool historyChangeDone = false;
    webkit_web_view_evaluate_javascript(webView.get(), "history.pushState(null, '', '#old-document')", -1, nullptr, nullptr, nullptr, [](GObject*, GAsyncResult*, gpointer userData) {
        *static_cast<bool*>(userData) = true;
    }, &historyChangeDone);
    test->waitUntil([&] {
        return historyChangeDone;
    });
    auto barrierID = test->sendCommandToBackend("getBrowsingContexts"_s);
    test->waitUntil([&] {
        return !!test->responseForCommand(barrierID);
    });
    g_assert_null(test->responseForCommand(heldCommandID).get());
    serveHeldReplacement();
    response = test->waitForResponse(heldCommandID);
    g_assert_nonnull(response->getObject("result"_s).get());
    ASSERT_CMP_CSTRING(webkit_web_view_get_uri(webView.get()), ==, slowReplacementURI);
    g_signal_handler_disconnect(webView.get(), policySignalID);
    s_heldPolicyDecision = nullptr;

    // A navigate sent while the error page for a failed load is being loaded: that load may cancel the policy
    // check of the command's navigation, and has no navigation of its own. The command still completes.
    auto unreachableURI = makeUTF8CString(makeString("http://127.0.0.1:"_s, s_unreachablePort, '/'));
    response = test->navigateAndWaitForResponse(pageHandle, unreachableURI);
    g_assert_nonnull(response->getObject("result"_s).get());
    response = test->navigateAndWaitForResponse(pageHandle, targetURI);
    g_assert_nonnull(response->getObject("result"_s).get());

    // A wait with the eager strategy normally ends with the document load, which a navigation that failed before
    // committing never reaches: here the second command's navigation cancels the first one's provisional load.
    test->waitUntil([&] {
        return !webkit_web_view_is_loading(webView.get());
    });
    s_stalledLoadWasRequested = false;
    auto eagerCommandID = test->sendNavigateCommand(pageHandle, String::fromUTF8(kServer->getURIForPath("/stall").span()), "Eager"_s);
    test->waitUntil([&] {
        return s_stalledLoadWasRequested;
    });
    auto failingCommandID = test->sendNavigateCommand(pageHandle, String::fromUTF8(unreachableURI.span()));
    g_assert_nonnull(test->waitForResponse(failingCommandID)->getObject("result"_s).get());
    g_assert_nonnull(test->waitForResponse(eagerCommandID)->getObject("result"_s).get());

    // A wait that is not bound to a navigation (waitForNavigationToComplete, which WebDriver sends after Element
    // Click) ends with the notification its strategy specifies only: with the eager strategy, the document load
    // of the new page, not the end of the old page's load when the new navigation stops it.
    response = test->waitForResponse(test->sendNavigateCommand(pageHandle, String::fromUTF8(kServer->getURIForPath("/slow-image-page").span()), "Eager"_s));
    g_assert_nonnull(response->getObject("result"_s).get());
    g_assert_true(webkit_web_view_is_loading(webView.get()));
    s_slowScriptWasServed = false;
    webkit_web_view_evaluate_javascript(webView.get(), makeUTF8CString(makeString("location.href = '"_s, String::fromUTF8(kServer->getURIForPath("/slow-script-page").span()), '\'')).legacyCStringPointer(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    auto waitCommandID = test->sendCommandToBackend("waitForNavigationToComplete"_s, makeString("{\"browsingContextHandle\":\""_s, pageHandle, "\",\"pageLoadStrategy\":\"Eager\",\"pageLoadTimeout\":10000}"_s));
    g_assert_nonnull(test->waitForResponse(waitCommandID)->getObject("result"_s).get());
    g_assert_true(s_slowScriptWasServed);

    // A fragment change the loading document makes to itself is reported with that document's navigation. It
    // does not complete the command either: the load, or the document load for the eager strategy, is not done.
    auto anchorURI = kServer->getURIForPath("/anchor-while-parsing");
    response = test->navigateAndWaitForResponse(pageHandle, anchorURI);
    g_assert_nonnull(response->getObject("result"_s).get());
    g_assert_false(webkit_web_view_is_loading(webView.get()));
    ASSERT_CMP_CSTRING(webkit_web_view_get_uri(webView.get()), ==, makeUTF8CString(makeString(String::fromUTF8(anchorURI.span()), "#changed"_s)));
    s_slowScriptWasServed = false;
    response = test->waitForResponse(test->sendNavigateCommand(pageHandle, String::fromUTF8(anchorURI.span()), "Eager"_s));
    g_assert_nonnull(response->getObject("result"_s).get());
    g_assert_true(s_slowScriptWasServed);
}

static bool browsingContextsResponseListsHandle(const JSON::Object& response, const String& handle)
{
    auto result = response.getObject("result"_s);
    g_assert_nonnull(result.get());
    auto contexts = result->getArray("contexts"_s);
    g_assert_nonnull(contexts.get());
    for (auto& context : *contexts) {
        auto object = context->asObject();
        if (object && object->getString("handle"_s) == handle)
            return true;
    }
    return false;
}

// Only one automation session can be established per test process, so this runs inside the session of
// testAutomationSessionRequestSession() instead of being a test of its own.
static void checkCloseWindowWaitsForThePageToClose(AutomationTest* test)
{
    // A client may close the view some time after it is asked to, as GTK MiniBrowser does: it destroys the view's
    // window, which GTK disposes of later. Close Window replies with the remaining windows, so it must not complete
    // before the page is gone.
    auto webView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    g_assert_true(test->createTopLevelBrowsingContext(webView.get()));
    auto createResponse = JSON::Value::parseJSON(String::fromUTF8(test->m_message.span()));
    g_assert_nonnull(createResponse.get());
    auto createResult = createResponse->asObject()->getObject("result"_s);
    g_assert_nonnull(createResult.get());
    String pageHandle = createResult->getString("handle"_s);
    g_assert_false(pageHandle.isEmpty());

    unsigned closeRequests = 0;
    auto closeSignalID = g_signal_connect(webView.get(), "close", G_CALLBACK(+[](WebKitWebView*, unsigned* closeRequests) {
        ++*closeRequests;
    }), &closeRequests);

    auto closeCommandID = test->sendCommandToBackend("closeBrowsingContext"_s, makeString("{\"handle\":\""_s, pageHandle, "\"}"_s));
    test->waitUntil([&] {
        return closeRequests > 0;
    });

    // A second close while the first is pending gets the same reply, without asking the client again.
    auto secondCloseCommandID = test->sendCommandToBackend("closeBrowsingContext"_s, makeString("{\"handle\":\""_s, pageHandle, "\"}"_s));

    // The client has not closed the view yet: commands sent after the close are answered, the close is not.
    auto barrierID = test->sendCommandToBackend("getBrowsingContexts"_s);
    auto barrierResponse = test->waitForResponse(barrierID);
    g_assert_true(browsingContextsResponseListsHandle(*barrierResponse, pageHandle));
    g_assert_null(test->responseForCommand(closeCommandID).get());
    g_assert_null(test->responseForCommand(secondCloseCommandID).get());
    g_assert_cmpuint(closeRequests, ==, 1);

    // The client closes the view later, from an idle callback. Disposing of the view closes its page.
    g_signal_handler_disconnect(webView.get(), closeSignalID);
    g_idle_add([](gpointer userData) -> gboolean {
        auto& view = *static_cast<GRefPtr<WebKitWebView>*>(userData);
        g_object_run_dispose(G_OBJECT(view.get()));
        view = nullptr;
        return G_SOURCE_REMOVE;
    }, &webView);
    test->waitUntil([&] {
        return !webView;
    });

    // Disposing of the view replied to both closes, so the replies come before the reply to a command sent after it.
    // Had the closes been left to the fallback timeout instead, they would come after it.
    auto contextsResponse = test->waitForResponse(test->sendCommandToBackend("getBrowsingContexts"_s));
    auto closeResponse = test->responseForCommand(closeCommandID);
    g_assert_nonnull(closeResponse.get());
    g_assert_nonnull(closeResponse->getObject("result"_s).get());
    auto secondCloseResponse = test->responseForCommand(secondCloseCommandID);
    g_assert_nonnull(secondCloseResponse.get());
    g_assert_nonnull(secondCloseResponse->getObject("result"_s).get());
    g_assert_false(browsingContextsResponseListsHandle(*contextsResponse, pageHandle));
}

#if ENABLE(WEBDRIVER_BIDI)
struct IframeRealm {
    String identifier;
    String browsingContext;
};

static Ref<JSON::Array> getRealms(AutomationTest& test, int commandIdentifier, Ref<JSON::Object>&& parameters = JSON::Object::create())
{
    auto response = test.sendBidiCommandAndWait(commandIdentifier, "script.getRealms"_s, WTF::move(parameters));
    auto result = response->getObject("result"_s);
    g_assert_true(!!result);
    auto realms = result->getArray("realms"_s);
    g_assert_true(!!realms);
    return realms.releaseNonNull();
}

static void subscribeToEvents(AutomationTest& test, int commandIdentifier, std::initializer_list<ASCIILiteral> eventNames)
{
    auto parameters = JSON::Object::create();
    auto events = JSON::Array::create();
    for (auto eventName : eventNames)
        events->pushString(eventName);
    parameters->setArray("events"_s, WTF::move(events));
    test.sendBidiCommandAndWait(commandIdentifier, "session.subscribe"_s, WTF::move(parameters));
}

static Ref<JSON::Object> evaluateInContext(AutomationTest& test, int commandIdentifier, const String& expression, const String& browsingContext, bool awaitPromise = false)
{
    auto parameters = JSON::Object::create();
    parameters->setString("expression"_s, expression);
    parameters->setBoolean("awaitPromise"_s, awaitPromise);
    auto target = JSON::Object::create();
    target->setString("context"_s, browsingContext);
    parameters->setObject("target"_s, WTF::move(target));
    return test.sendBidiCommandAndWait(commandIdentifier, "script.evaluate"_s, WTF::move(parameters));
}

static String getIframeBrowsingContext(AutomationTest& test, int commandIdentifier, const String& topLevelBrowsingContext)
{
    auto parameters = JSON::Object::create();
    parameters->setString("root"_s, topLevelBrowsingContext);
    auto response = test.sendBidiCommandAndWait(commandIdentifier, "browsingContext.getTree"_s, WTF::move(parameters));
    auto result = response->getObject("result"_s);
    g_assert_true(!!result);
    auto contexts = result->getArray("contexts"_s);
    g_assert_true(!!contexts);
    g_assert_cmpuint(contexts->length(), ==, 1);
    auto topLevelContext = contexts->get(0)->asObject();
    g_assert_true(!!topLevelContext);
    g_assert_true(topLevelContext->getString("context"_s) == topLevelBrowsingContext);
    auto children = topLevelContext->getArray("children"_s);
    g_assert_true(!!children);
    g_assert_cmpuint(children->length(), ==, 1);
    auto iframeContext = children->get(0)->asObject();
    g_assert_true(!!iframeContext);
    auto iframeBrowsingContext = iframeContext->getString("context"_s);
    g_assert_false(iframeBrowsingContext.isEmpty());
    return iframeBrowsingContext;
}

// FIXME: This GLib-only coverage should be removed after the corresponding WPT coverage is imported and passing.
// https://bugs.webkit.org/show_bug.cgi?id=330835
static void verifyIframeRealmEnumeration(AutomationTest& test, WebKitWebView* webView, const String& topLevelBrowsingContext)
{
    auto pageURI = kServer->getURIForPath("/iframe-realm-enumeration.html");
    String expectedOrigin = URL { String::fromUTF8(pageURI.span()).releaseImpl() }.protocolHostAndPort();
    test.loadURIAndWait(webView, pageURI.legacyCStringPointer());

    auto iframeBrowsingContext = getIframeBrowsingContext(test, 1, topLevelBrowsingContext);
    // No script command has run in the iframe, so getRealms must create its normal-world realm.
    auto realms = getRealms(test, 2);
    g_assert_cmpuint(realms->length(), ==, 2);

    String topLevelRealmIdentifier;
    std::optional<IframeRealm> iframeRealm;
    for (size_t index = 0; index < realms->length(); ++index) {
        auto realm = realms->get(index)->asObject();
        g_assert_true(!!realm);
        g_assert_true(realm->getString("type"_s) == "window"_s);
        g_assert_true(realm->getString("origin"_s) == expectedOrigin);

        auto browsingContext = realm->getString("context"_s);
        if (browsingContext == topLevelBrowsingContext) {
            g_assert_true(topLevelRealmIdentifier.isEmpty());
            topLevelRealmIdentifier = realm->getString("realm"_s);
            continue;
        }

        g_assert_false(!!iframeRealm);
        iframeRealm = IframeRealm { realm->getString("realm"_s), WTF::move(browsingContext) };
    }

    g_assert_false(topLevelRealmIdentifier.isEmpty());
    g_assert_true(!!iframeRealm);
    g_assert_false(iframeRealm->identifier.isEmpty());
    g_assert_false(iframeRealm->browsingContext.isEmpty());
    g_assert_true(iframeRealm->browsingContext == iframeBrowsingContext);

    auto topLevelFilterParameters = JSON::Object::create();
    topLevelFilterParameters->setString("context"_s, topLevelBrowsingContext);
    auto topLevelFilteredRealms = getRealms(test, 3, WTF::move(topLevelFilterParameters));
    g_assert_cmpuint(topLevelFilteredRealms->length(), ==, 1);
    auto topLevelFilteredRealm = topLevelFilteredRealms->get(0)->asObject();
    g_assert_true(!!topLevelFilteredRealm);
    g_assert_true(topLevelFilteredRealm->getString("realm"_s) == topLevelRealmIdentifier);
    g_assert_true(topLevelFilteredRealm->getString("context"_s) == topLevelBrowsingContext);

    auto filterParameters = JSON::Object::create();
    filterParameters->setString("context"_s, iframeRealm->browsingContext);
    auto filteredRealms = getRealms(test, 4, WTF::move(filterParameters));
    g_assert_cmpuint(filteredRealms->length(), ==, 1);
    auto filteredRealm = filteredRealms->get(0)->asObject();
    g_assert_true(!!filteredRealm);
    g_assert_true(filteredRealm->getString("realm"_s) == iframeRealm->identifier);
    g_assert_true(filteredRealm->getString("context"_s) == iframeRealm->browsingContext);

    auto evaluateParameters = JSON::Object::create();
    evaluateParameters->setString("expression"_s, "1 + 2"_s);
    evaluateParameters->setBoolean("awaitPromise"_s, false);
    auto evaluateTarget = JSON::Object::create();
    evaluateTarget->setString("context"_s, iframeRealm->browsingContext);
    evaluateParameters->setObject("target"_s, WTF::move(evaluateTarget));
    auto evaluateResponse = test.sendBidiCommandAndWait(5, "script.evaluate"_s, WTF::move(evaluateParameters));
    auto evaluateResult = evaluateResponse->getObject("result"_s);
    g_assert_true(!!evaluateResult);
    g_assert_true(evaluateResult->getString("realm"_s) == iframeRealm->identifier);

    // Use a new scriptless iframe so callFunction, rather than getRealms, creates this realm.
    test.loadURIAndWait(webView, pageURI.legacyCStringPointer());
    auto callFunctionIframeBrowsingContext = getIframeBrowsingContext(test, 6, topLevelBrowsingContext);
    g_assert_true(callFunctionIframeBrowsingContext != iframeBrowsingContext);

    auto callFunctionParameters = JSON::Object::create();
    callFunctionParameters->setString("functionDeclaration"_s, "() => 1"_s);
    callFunctionParameters->setBoolean("awaitPromise"_s, false);
    auto callFunctionTarget = JSON::Object::create();
    callFunctionTarget->setString("context"_s, callFunctionIframeBrowsingContext);
    callFunctionParameters->setObject("target"_s, WTF::move(callFunctionTarget));
    auto callFunctionResponse = test.sendBidiCommandAndWait(7, "script.callFunction"_s, WTF::move(callFunctionParameters));
    auto callFunctionResult = callFunctionResponse->getObject("result"_s);
    g_assert_true(!!callFunctionResult);
    auto callFunctionRealm = callFunctionResult->getString("realm"_s);
    g_assert_false(callFunctionRealm.isEmpty());

    auto callFunctionFilterParameters = JSON::Object::create();
    callFunctionFilterParameters->setString("context"_s, callFunctionIframeBrowsingContext);
    auto callFunctionRealms = getRealms(test, 8, WTF::move(callFunctionFilterParameters));
    g_assert_cmpuint(callFunctionRealms->length(), ==, 1);
    auto callFunctionRealmInfo = callFunctionRealms->get(0)->asObject();
    g_assert_true(!!callFunctionRealmInfo);
    g_assert_true(callFunctionRealmInfo->getString("realm"_s) == callFunctionRealm);
    g_assert_true(callFunctionRealmInfo->getString("context"_s) == callFunctionIframeBrowsingContext);
    g_assert_true(callFunctionRealmInfo->getString("origin"_s) == expectedOrigin);
}

static void assertPreloadScriptState(AutomationTest& test, WebKitWebView* webView, const char* expression)
{
    struct State {
        GMainLoop* loop;
        const char* expression;
        bool completed { false };
    } state { test.m_mainLoop.get(), expression };
    webkit_web_view_evaluate_javascript(webView, expression, -1, nullptr, nullptr, nullptr, [](GObject* object, GAsyncResult* result, gpointer data) {
        auto& state = *static_cast<State*>(data);
        GUniqueOutPtr<GError> error;
        GRefPtr value = adoptGRef(webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(object), result, &error.outPtr()));
        bool success = value && jsc_value_is_boolean(value.get()) && jsc_value_to_boolean(value.get());
        if (!success)
            g_test_message("Expected preload state: %s", state.expression);
        g_assert_no_error(error.get());
        g_assert_true(success);
        state.completed = true;
        g_main_loop_quit(state.loop);
    }, &state);
    while (!state.completed)
        g_main_loop_run(state.loop);
}

static void testBidiPreloadScriptScope(AutomationTest* test, gconstpointer)
{
    webkit_web_context_set_automation_allowed(test->m_webContext.get(), TRUE);
    auto sessionID = makeUTF8CString(createVersion4UUIDString());
    g_assert_nonnull(test->requestSession(sessionID));
    test->setupIfNeeded();

    auto globalParameters = JSON::Object::create();
    globalParameters->setString("functionDeclaration"_s, "() => { window.globalPreloadRan = true; }"_s);
    test->sendBidiCommandAndWait(1, "script.addPreloadScript"_s, WTF::move(globalParameters));

    auto defaultContextParameters = JSON::Object::create();
    defaultContextParameters->setString("functionDeclaration"_s, "() => { window.defaultPreloadRan = true; }"_s);
    auto userContexts = JSON::Array::create();
    userContexts->pushString("default"_s);
    defaultContextParameters->setArray("userContexts"_s, WTF::move(userContexts));
    test->sendBidiCommandAndWait(2, "script.addPreloadScript"_s, WTF::move(defaultContextParameters));

    auto controlledWebView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    g_assert_true(test->createTopLevelBrowsingContext(controlledWebView.get()));
    auto uri = kServer->getURIForPath("/");
    test->loadURIAndWait(controlledWebView.get(), uri.legacyCStringPointer());
    assertPreloadScriptState(*test, controlledWebView.get(), "window.defaultPreloadRan === true && window.globalPreloadRan === true");

    auto uncontrolledWebView = test->createWebView();
    test->loadURIAndWait(uncontrolledWebView.get(), uri.legacyCStringPointer());
    assertPreloadScriptState(*test, uncontrolledWebView.get(), "window.globalPreloadRan === undefined");
}

static void testBidiCallFunctionNavigationCancelsPendingCommand(AutomationTest* test, gconstpointer)
{
    webkit_web_context_set_automation_allowed(test->m_webContext.get(), TRUE);
    auto sessionID = makeUTF8CString(createVersion4UUIDString());
    g_assert_nonnull(test->requestSession(sessionID));

    auto webView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    g_assert_true(webkit_web_view_is_controlled_by_automation(webView.get()));
    g_assert_true(test->createTopLevelBrowsingContext(webView.get()));
    auto topLevelBrowsingContext = test->browsingContextHandleFromLastResponse();

    auto pendingParameters = JSON::Object::create();
    pendingParameters->setString("functionDeclaration"_s, "() => { window.pendingCallStarted = true; return new Promise(() => { }); }"_s);
    pendingParameters->setBoolean("awaitPromise"_s, true);
    auto pendingTarget = JSON::Object::create();
    pendingTarget->setString("context"_s, topLevelBrowsingContext);
    pendingParameters->setObject("target"_s, WTF::move(pendingTarget));
    test->sendBidiCommand(1, "script.callFunction"_s, WTF::move(pendingParameters));

    auto probeParameters = JSON::Object::create();
    probeParameters->setString("functionDeclaration"_s, "() => window.pendingCallStarted"_s);
    probeParameters->setBoolean("awaitPromise"_s, false);
    auto probeTarget = JSON::Object::create();
    probeTarget->setString("context"_s, topLevelBrowsingContext);
    probeParameters->setObject("target"_s, WTF::move(probeTarget));
    auto probeResponse = test->sendBidiCommandAndWait(2, "script.callFunction"_s, WTF::move(probeParameters));
    auto probeResult = probeResponse->getObject("result"_s);
    g_assert_true(!!probeResult);
    auto initialRealm = probeResult->getString("realm"_s);
    g_assert_false(initialRealm.isEmpty());
    auto probeRemoteValue = probeResult->getObject("result"_s);
    g_assert_true(!!probeRemoteValue);
    g_assert_true(probeRemoteValue->getBoolean("value"_s).value_or(false));

    test->loadURIAndWait(webView.get(), kServer->getURIForPath("/replacement-parent.html").legacyCStringPointer());

    auto replacementParameters = JSON::Object::create();
    replacementParameters->setString("functionDeclaration"_s, "() => 1"_s);
    replacementParameters->setBoolean("awaitPromise"_s, false);
    auto replacementTarget = JSON::Object::create();
    replacementTarget->setString("context"_s, topLevelBrowsingContext);
    replacementParameters->setObject("target"_s, WTF::move(replacementTarget));
    auto replacementResponse = test->sendBidiCommandAndWait(3, "script.callFunction"_s, WTF::move(replacementParameters));
    auto replacementResult = replacementResponse->getObject("result"_s);
    g_assert_true(!!replacementResult);
    g_assert_true(replacementResult->getString("realm"_s) != initialRealm);

    auto pendingResponse = test->waitForBidiMessage([](const JSON::Object& message) {
        auto responseIdentifier = message.getInteger("id"_s);
        return responseIdentifier && *responseIdentifier == 1;
    });
    g_assert_true(!!pendingResponse);
    g_assert_true(pendingResponse->getString("type"_s) == "error"_s);
    g_assert_true(pendingResponse->getString("error"_s) == "no such frame"_s);
    g_assert_false(!!test->takeBidiMessage([](const JSON::Object& message) {
        auto responseIdentifier = message.getInteger("id"_s);
        return responseIdentifier && *responseIdentifier == 1;
    }));
}

static size_t childCount(JSON::Object& navigableInfo)
{
    auto children = navigableInfo.getArray("children"_s);
    g_assert_nonnull(children.get());
    return children->length();
}

static Ref<JSON::Object> onlyChild(JSON::Object& navigableInfo)
{
    g_assert_cmpuint(childCount(navigableInfo), ==, 1);
    auto child = navigableInfo.getArray("children"_s)->get(0)->asObject();
    g_assert_nonnull(child.get());
    return child.releaseNonNull();
}

struct NestedFrames {
    String outer;
    String inner;
};

static std::optional<NestedFrames> findCreatedNestedFrames(const AutomationTest& test, const String& parentHandle)
{
    auto events = test.bidiEvents("browsingContext.contextCreated"_s);
    NestedFrames frames;
    for (auto& event : events) {
        if (event->getString("parent"_s) == parentHandle)
            frames.outer = event->getString("context"_s);
    }
    for (auto& event : events) {
        if (!frames.outer.isEmpty() && event->getString("parent"_s) == frames.outer)
            frames.inner = event->getString("context"_s);
    }
    if (frames.inner.isEmpty())
        return std::nullopt;
    return frames;
}

static NestedFrames loadNestedFrames(AutomationTest& test, WebKitWebView* webView, const String& pageHandle, const char* path)
{
    test.m_bidiMessages.clear();
    test.loadURIAndWait(webView, kServer->getURIForPath(path).legacyCStringPointer());
    std::optional<NestedFrames> frames;
    test.waitUntil([&] {
        frames = findCreatedNestedFrames(test, pageHandle);
        return !!frames;
    });
    return *frames;
}

// The reply follows the events that the UI process has already sent. Messages still on their way from a web process
// are not waited for.
static void waitForEventsAlreadySentByUIProcess(AutomationTest& test)
{
    test.waitForResponse(test.sendCommandToBackend("getBrowsingContexts"_s));
}

#if OS(LINUX)
static std::optional<uint64_t> protocolRealmProcessIdentifier(const String& realmIdentifier)
{
    if (!realmIdentifier.startsWith("realm-"_s))
        return std::nullopt;

    auto serializedIdentifier = realmIdentifier.substring(6);
    auto separatorPosition = serializedIdentifier.find('-');
    if (separatorPosition == notFound || !separatorPosition || separatorPosition == serializedIdentifier.length() - 1
        || serializedIdentifier.find('-', separatorPosition + 1) != notFound)
        return std::nullopt;

    auto processIdentifier = parseInteger<uint64_t>(serializedIdentifier.left(separatorPosition));
    auto localIdentifier = parseInteger<uint64_t>(serializedIdentifier.substring(separatorPosition + 1));
    if (!processIdentifier || !*processIdentifier || !localIdentifier || !*localIdentifier)
        return std::nullopt;
    return processIdentifier;
}

static std::optional<pid_t> webProcessPIDForProtocolIdentifier(uint64_t processIdentifier)
{
#if PLATFORM(WPE)
    constexpr auto webProcessName = "WPEWebProcess"_s;
#else
    constexpr auto webProcessName = "WebKitWebProces"_s;
#endif
    auto expectedIdentifier = String::number(processIdentifier);
    std::optional<pid_t> matchingProcess;
    GUniquePtr<GDir> directory(g_dir_open("/proc", 0, nullptr));
    g_assert_nonnull(directory.get());

    while (const char* name = g_dir_read_name(directory.get())) {
        auto pid = parseInteger<pid_t>(StringView::fromLatin1(name));
        if (!pid)
            continue;

        GUniquePtr<char> statPath(g_build_filename("/proc", name, "stat", nullptr));
        GUniqueOutPtr<char> statContents;
        if (!g_file_get_contents(statPath.get(), &statContents.outPtr(), nullptr, nullptr))
            continue;

        auto stat = String::fromUTF8(statContents.get());
        auto processNameStart = stat.find('(');
        auto processNameEnd = stat.reverseFind(')');
        if (processNameStart == notFound || processNameEnd == notFound || processNameEnd < processNameStart)
            continue;
        if (!stat.substring(processNameStart + 1, processNameEnd - processNameStart - 1).startsWith(webProcessName))
            continue;

        auto statFields = stat.substring(processNameEnd + 2).split(' ');
        if (statFields.size() < 2)
            continue;
        auto parentPID = parseInteger<pid_t>(statFields[1]);
        if (!parentPID || *parentPID != getpid())
            continue;

        GUniquePtr<char> commandLinePath(g_build_filename("/proc", name, "cmdline", nullptr));
        GUniqueOutPtr<char> commandLine;
        gsize commandLineLength = 0;
        if (!g_file_get_contents(commandLinePath.get(), &commandLine.outPtr(), &commandLineLength, nullptr))
            continue;

        // The normal GLib API test launcher starts the web process directly and passes the WebCore process identifier
        // as its first argument. WEB_PROCESS_CMD_PREFIX or a debugging wrapper changes this layout and is unsupported here.
        auto executableLength = strnlen(commandLine.get(), commandLineLength);
        if (executableLength >= commandLineLength)
            continue;
        auto* identifierArgument = commandLine.get() + executableLength + 1;
        if (String::fromUTF8(identifierArgument) != expectedIdentifier)
            continue;

        g_assert_false(!!matchingProcess);
        matchingProcess = *pid;
    }
    return matchingProcess;
}

struct PageRealms {
    String topLevel;
    IframeRealm iframe;
};

static PageRealms getPageRealms(AutomationTest& test, int commandIdentifier, const String& topLevelBrowsingContext)
{
    String topLevelRealm;
    std::optional<IframeRealm> iframeRealm;
    auto realms = getRealms(test, commandIdentifier);
    for (size_t index = 0; index < realms->length(); ++index) {
        auto realm = realms->get(index)->asObject();
        if (!realm || realm->getString("type"_s) != "window"_s)
            continue;

        auto browsingContext = realm->getString("context"_s);
        if (browsingContext == topLevelBrowsingContext) {
            g_assert_true(topLevelRealm.isEmpty());
            topLevelRealm = realm->getString("realm"_s);
            continue;
        }

        g_assert_false(!!iframeRealm);
        iframeRealm = IframeRealm { realm->getString("realm"_s), WTF::move(browsingContext) };
    }

    g_assert_false(topLevelRealm.isEmpty());
    g_assert_true(!!iframeRealm);
    g_assert_false(iframeRealm->identifier.isEmpty());
    return { WTF::move(topLevelRealm), WTF::move(*iframeRealm) };
}

static void testBidiPreloadScriptFirstDocumentAcrossProcesses(AutomationTest* test, gconstpointer)
{
    webkit_web_context_set_automation_allowed(test->m_webContext.get(), TRUE);
    auto sessionID = makeUTF8CString(createVersion4UUIDString());
    g_assert_nonnull(test->requestSession(sessionID));

    auto webView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    g_assert_true(test->createTopLevelBrowsingContext(webView.get()));
    auto topLevelContext = test->browsingContextHandleFromLastResponse();

    auto processForResult = [](const JSON::Object& response) {
        auto result = response.getObject("result"_s);
        g_assert_true(!!result);
        auto value = result->getObject("result"_s);
        g_assert_true(!!value);
        g_assert_true(value->getBoolean("value"_s).value_or(false));
        auto processIdentifier = protocolRealmProcessIdentifier(result->getString("realm"_s));
        g_assert_true(processIdentifier.has_value());
        return *processIdentifier;
    };

    g_test_message("Loading the initial top-level document");
    test->loadURIAndWait(webView.get(), kServer->getURIForPath("/").legacyCStringPointer());
    auto initialProcess = processForResult(evaluateInContext(*test, 1, "true"_s, topLevelContext).get());

    auto registerPreload = [&](int commandIdentifier, const String& context) {
        auto parameters = JSON::Object::create();
        parameters->setString("functionDeclaration"_s, "() => { window.preloadBeforeParser = document.readyState === 'loading' && !document.documentElement; window.preloadCount = (window.preloadCount ?? 0) + 1; }"_s);
        auto contexts = JSON::Array::create();
        contexts->pushString(context);
        parameters->setArray("contexts"_s, WTF::move(contexts));
        test->sendBidiCommandAndWait(commandIdentifier, "script.addPreloadScript"_s, WTF::move(parameters));
    };
    registerPreload(2, topLevelContext);

    // Changing cross-origin isolation forces a process swap during automation.
    g_test_message("Navigating to a cross-origin isolated document");
    test->loadURIAndWait(webView.get(), kServer->getURIForPath("/preload-process-swap.html").legacyCStringPointer());
    auto expected = "window.preloadBeforeParser === true && window.preloadCount === 1"_s;
    auto swappedProcess = processForResult(evaluateInContext(*test, 3, makeString("crossOriginIsolated && ("_s, expected, ')'), topLevelContext).get());
    g_assert_cmpuint(swappedProcess, !=, initialProcess);

    g_test_message("Loading a site-isolated page with a same-site iframe");
    auto siteIsolatedView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    enableSiteIsolation(siteIsolatedView.get());
    g_assert_true(test->createTopLevelBrowsingContext(siteIsolatedView.get()));
    auto siteIsolatedContext = test->browsingContextHandleFromLastResponse();
    test->loadURIAndWait(siteIsolatedView.get(), kServer->getURIForPath("/iframe-realm-lifecycle.html").legacyCStringPointer());
    auto iframeContext = getIframeBrowsingContext(*test, 4, siteIsolatedContext);
    auto parentProcess = processForResult(evaluateInContext(*test, 5, "true"_s, siteIsolatedContext).get());
    auto originalIframeProcess = processForResult(evaluateInContext(*test, 6, "true"_s, iframeContext).get());
    g_assert_cmpuint(originalIframeProcess, ==, parentProcess);
    registerPreload(7, siteIsolatedContext);

    g_test_message("Navigating the iframe to another site");
    auto iframeURL = makeString("http://localhost:"_s, kServer->port(), "/iframe.html"_s);
    auto navigateIframe = makeString(
        "new Promise(resolve => { const iframe = document.querySelector('iframe'); "_s,
        "iframe.onload = () => resolve(true); iframe.src = '"_s, iframeURL,
        "'; })"_s);
    processForResult(evaluateInContext(*test, 8, navigateIframe, siteIsolatedContext, true).get());
    auto iframeProcess = processForResult(evaluateInContext(*test, 9, makeString("location.hostname === 'localhost' && ("_s, expected, ')'), iframeContext).get());
    g_assert_cmpuint(iframeProcess, !=, parentProcess);
}

static bool isRealmEvent(const JSON::Object& message, ASCIILiteral method, const String& realmIdentifier)
{
    if (message.getString("method"_s) != method)
        return false;
    auto parameters = message.getObject("params"_s);
    return parameters && parameters->getString("realm"_s) == realmIdentifier;
}

static Ref<JSON::Object> waitForRealmDestroyed(AutomationTest& test, const String& realmIdentifier)
{
    auto message = test.waitForBidiMessage([&](const JSON::Object& message) {
        return isRealmEvent(message, "script.realmDestroyed"_s, realmIdentifier);
    });
    g_assert_true(!!message);
    return message.releaseNonNull();
}

static String waitForReplacementRealmCreated(AutomationTest& test, const IframeRealm& previousRealm)
{
    auto message = test.waitForBidiMessage([&](const JSON::Object& message) {
        if (message.getString("method"_s) != "script.realmCreated"_s)
            return false;
        auto parameters = message.getObject("params"_s);
        return parameters && parameters->getString("context"_s) == previousRealm.browsingContext
            && parameters->getString("realm"_s) != previousRealm.identifier;
    });
    g_assert_true(!!message);
    auto parameters = message->getObject("params"_s);
    g_assert_true(!!parameters);
    auto realmIdentifier = parameters->getString("realm"_s);
    g_assert_false(realmIdentifier.isEmpty());
    return realmIdentifier;
}

static void assertRealmWasDestroyedOnce(AutomationTest& test, int commandIdentifier, const String& realmIdentifier)
{
    // The response follows events already sent by the UIProcess, so it is a barrier before checking for a duplicate.
    getRealms(test, commandIdentifier);
    g_assert_false(!!test.takeBidiMessage([&](const JSON::Object& message) {
        return isRealmEvent(message, "script.realmDestroyed"_s, realmIdentifier);
    }));
}

static void testBidiIframeRealmDestroyedWhenIframeProcessTerminates(AutomationTest* test, gconstpointer)
{
    webkit_web_context_set_automation_allowed(test->m_webContext.get(), TRUE);
    auto sessionID = makeUTF8CString(createVersion4UUIDString());
    g_assert_nonnull(test->requestSession(sessionID));

    auto webView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    g_assert_true(webkit_web_view_is_controlled_by_automation(webView.get()));
    enableSiteIsolation(webView.get());
    g_assert_true(test->createTopLevelBrowsingContext(webView.get()));
    auto topLevelBrowsingContext = test->browsingContextHandleFromLastResponse();

    test->loadURIAndWait(webView.get(), kServer->getURIForPath("/iframe-realm-lifecycle.html").legacyCStringPointer());
    auto initialRealms = getPageRealms(*test, 1, topLevelBrowsingContext);
    auto topLevelProcessIdentifier = protocolRealmProcessIdentifier(initialRealms.topLevel);
    g_assert_true(!!topLevelProcessIdentifier);

    subscribeToEvents(*test, 2, { "script.realmCreated"_s, "script.realmDestroyed"_s, "browsingContext.contextCreated"_s, "browsingContext.contextDestroyed"_s });
    auto crossSiteIframeURL = makeString("http://localhost:"_s, kServer->port(), "/replacement-iframe.html"_s);
    evaluateInContext(*test, 3, makeString("document.querySelector('iframe').src = \""_s, crossSiteIframeURL, "\";"_s), topLevelBrowsingContext);
    auto iframeRealm = waitForReplacementRealmCreated(*test, initialRealms.iframe);
    auto iframeProcessIdentifier = protocolRealmProcessIdentifier(iframeRealm);
    g_assert_true(!!iframeProcessIdentifier);
    g_assert_cmpuint(*iframeProcessIdentifier, !=, *topLevelProcessIdentifier);

    // The iframe's previous process detached it when it moved, but the iframe is not destroyed.
    std::optional<NestedFrames> nestedFrames;
    test->waitUntil([&] {
        nestedFrames = findCreatedNestedFrames(*test, initialRealms.iframe.browsingContext);
        return !!nestedFrames;
    });
    // The top-level process replies after the iframe it detached.
    evaluateInContext(*test, 6, "0"_s, topLevelBrowsingContext);
    waitForEventsAlreadySentByUIProcess(*test);
    g_assert_true(test->bidiEvents("browsingContext.contextDestroyed"_s).isEmpty());

    auto topLevelProcess = webProcessPIDForProtocolIdentifier(*topLevelProcessIdentifier);
    auto iframeProcess = webProcessPIDForProtocolIdentifier(*iframeProcessIdentifier);
    g_assert_true(!!topLevelProcess);
    g_assert_true(!!iframeProcess);
    g_assert_cmpint(*iframeProcess, !=, *topLevelProcess);
    g_assert_cmpint(kill(*iframeProcess, SIGKILL), ==, 0);

    auto destroyedEvent = waitForRealmDestroyed(*test, iframeRealm);
    auto parameters = destroyedEvent->getObject("params"_s);
    g_assert_true(!!parameters);
    g_assert_false(!!parameters->getValue("context"_s));
    g_assert_cmpint(kill(*topLevelProcess, 0), ==, 0);

    bool topLevelRealmIsListed = false;
    auto activeRealms = getRealms(*test, 4);
    for (size_t index = 0; index < activeRealms->length(); ++index) {
        auto realm = activeRealms->get(index)->asObject();
        g_assert_true(!!realm);
        auto realmIdentifier = realm->getString("realm"_s);
        g_assert_true(realmIdentifier != iframeRealm);
        if (realmIdentifier == initialRealms.topLevel)
            topLevelRealmIsListed = true;
    }
    g_assert_true(topLevelRealmIsListed);
    assertRealmWasDestroyedOnce(*test, 5, iframeRealm);

    // The UI process removes the frames of the terminated process from the bottom up, yet one event reports the subtree.
    test->waitUntil([&] {
        return !test->bidiEvents("browsingContext.contextDestroyed"_s).isEmpty();
    });
    waitForEventsAlreadySentByUIProcess(*test);
    auto contextDestroyedEvents = test->bidiEvents("browsingContext.contextDestroyed"_s);
    g_assert_cmpuint(contextDestroyedEvents.size(), ==, 1);
    g_assert_true(contextDestroyedEvents[0]->getString("context"_s) == nestedFrames->outer);
    g_assert_true(contextDestroyedEvents[0]->getString("parent"_s) == initialRealms.iframe.browsingContext);
    auto innerFrame = onlyChild(contextDestroyedEvents[0].get());
    g_assert_true(innerFrame->getString("context"_s) == nestedFrames->inner);
    g_assert_cmpuint(childCount(innerFrame.get()), ==, 0);
}
#endif

static void testBidiContextDestroyedReportsSubtree(AutomationTest* test, gconstpointer)
{
    webkit_web_context_set_automation_allowed(test->m_webContext.get(), TRUE);
    auto sessionID = makeUTF8CString(createVersion4UUIDString());
    g_assert_nonnull(test->requestSession(sessionID));

    auto webView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    g_assert_true(test->createTopLevelBrowsingContext(webView.get()));
    auto pageHandle = test->browsingContextHandleFromLastResponse();

    subscribeToEvents(*test, 1, { "browsingContext.contextCreated"_s, "browsingContext.contextDestroyed"_s });

    // Removing the outer frame destroys the inner one first inside WebCore, yet one event reports both, under the
    // identifiers they were announced with.
    auto frames = loadNestedFrames(*test, webView.get(), pageHandle, "/nested-frames");
    test->m_bidiMessages.clear();
    evaluateInContext(*test, 2, "document.getElementById('outer').remove()"_s, pageHandle);
    waitForEventsAlreadySentByUIProcess(*test);
    auto destroyedEvents = test->bidiEvents("browsingContext.contextDestroyed"_s);
    g_assert_cmpuint(destroyedEvents.size(), ==, 1);
    g_assert_true(destroyedEvents[0]->getString("context"_s) == frames.outer);
    g_assert_true(destroyedEvents[0]->getString("parent"_s) == pageHandle);
    auto originalOpener = destroyedEvents[0]->getValue("originalOpener"_s);
    g_assert_nonnull(originalOpener.get());
    g_assert_true(originalOpener->isNull());
    auto innerFrame = onlyChild(destroyedEvents[0].get());
    g_assert_true(innerFrame->getString("context"_s) == frames.inner);
    g_assert_cmpuint(childCount(innerFrame.get()), ==, 0);

    // The child navigables of a document in the back/forward cache leave the frame tree, so leaving the document reports
    // them destroyed, and restoring it reports them created again, with the same identifiers, parents first.
    auto cachedFrames = loadNestedFrames(*test, webView.get(), pageHandle, "/cached-nested-frames");
    auto nextFrames = loadNestedFrames(*test, webView.get(), pageHandle, "/nested-frames");
    waitForEventsAlreadySentByUIProcess(*test);
    destroyedEvents = test->bidiEvents("browsingContext.contextDestroyed"_s);
    g_assert_cmpuint(destroyedEvents.size(), ==, 1);
    g_assert_true(destroyedEvents[0]->getString("context"_s) == cachedFrames.outer);
    g_assert_true(onlyChild(destroyedEvents[0].get())->getString("context"_s) == cachedFrames.inner);
    test->m_bidiMessages.clear();
    test->goBackAndWait(webView.get());
    test->waitUntil([&] {
        return !g_strcmp0(webkit_web_view_get_title(webView.get()), "restored");
    });
    waitForEventsAlreadySentByUIProcess(*test);
    destroyedEvents = test->bidiEvents("browsingContext.contextDestroyed"_s);
    g_assert_cmpuint(destroyedEvents.size(), ==, 1);
    g_assert_true(destroyedEvents[0]->getString("context"_s) == nextFrames.outer);
    auto createdEvents = test->bidiEvents("browsingContext.contextCreated"_s);
    g_assert_cmpuint(createdEvents.size(), ==, 2);
    g_assert_true(createdEvents[0]->getString("context"_s) == cachedFrames.outer);
    g_assert_true(createdEvents[0]->getString("parent"_s) == pageHandle);
    g_assert_true(createdEvents[1]->getString("context"_s) == cachedFrames.inner);
    g_assert_true(createdEvents[1]->getString("parent"_s) == cachedFrames.outer);

    // A page in the same context that automation does not control is not reported.
    auto otherWebView = test->createWebView();
    test->loadURIAndWait(otherWebView.get(), kServer->getURIForPath("/nested-frames").legacyCStringPointer());
    test->m_bidiMessages.clear();
    std::optional<bool> didRemoveFrame;
    webkit_web_view_evaluate_javascript(otherWebView.get(), "document.getElementById('outer').remove(); !document.getElementById('outer')", -1, nullptr, nullptr, nullptr, [](GObject* webView, GAsyncResult* result, gpointer userData) {
        GUniqueOutPtr<GError> error;
        GRefPtr<JSCValue> value = adoptGRef(webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(webView), result, &error.outPtr()));
        g_assert_no_error(error.get());
        *static_cast<std::optional<bool>*>(userData) = jsc_value_to_boolean(value.get());
    }, &didRemoveFrame);
    test->waitUntil([&] {
        return didRemoveFrame.has_value();
    });
    g_assert_true(*didRemoveFrame);
    waitForEventsAlreadySentByUIProcess(*test);
    g_assert_true(test->bidiEvents("browsingContext.contextDestroyed"_s).isEmpty());

    // Closing a page reports the page once, with the frames of its current document inside that single event.
    webView = nullptr;
    test->waitUntil([&] {
        return !test->bidiEvents("browsingContext.contextDestroyed"_s).isEmpty();
    });
    waitForEventsAlreadySentByUIProcess(*test);
    destroyedEvents = test->bidiEvents("browsingContext.contextDestroyed"_s);
    g_assert_cmpuint(destroyedEvents.size(), ==, 1);
    g_assert_true(destroyedEvents[0]->getString("context"_s) == pageHandle);
    auto parent = destroyedEvents[0]->getValue("parent"_s);
    g_assert_nonnull(parent.get());
    g_assert_true(parent->isNull());
    auto outerFrame = onlyChild(destroyedEvents[0].get());
    g_assert_true(outerFrame->getString("context"_s) == cachedFrames.outer);
    g_assert_true(onlyChild(outerFrame.get())->getString("context"_s) == cachedFrames.inner);
}

static void testBidiContextDestroyedReportsClosedOriginalOpener(AutomationTest* test, gconstpointer)
{
    webkit_web_context_set_automation_allowed(test->m_webContext.get(), TRUE);
    auto sessionID = makeUTF8CString(createVersion4UUIDString());
    g_assert_nonnull(test->requestSession(sessionID));

    auto openerWebView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    webkit_settings_set_javascript_can_open_windows_automatically(webkit_web_view_get_settings(openerWebView.get()), TRUE);
    g_assert_true(test->createTopLevelBrowsingContext(openerWebView.get()));
    auto openerHandle = test->browsingContextHandleFromLastResponse();
    subscribeToEvents(*test, 1, { "browsingContext.contextCreated"_s, "browsingContext.contextDestroyed"_s });
    test->loadURIAndWait(openerWebView.get(), kServer->getURIForPath("/target").legacyCStringPointer());

    struct Popup {
        AutomationTest& test;
        GRefPtr<WebKitWebView> webView;
    } popup { *test, nullptr };
    g_signal_connect(openerWebView.get(), "create", G_CALLBACK(+[](WebKitWebView* webView, WebKitNavigationAction*, Popup* popup) -> WebKitWebView* {
        popup->webView = popup->test.createWebView("related-view", webView, nullptr);
        return popup->webView.get();
    }), &popup);
    evaluateInContext(*test, 2, "window.open('/target'), 0"_s, openerHandle);
    test->waitUntil([&] {
        const char* uri = popup.webView ? webkit_web_view_get_uri(popup.webView.get()) : nullptr;
        return uri && g_str_has_suffix(uri, "/target") && !webkit_web_view_is_loading(popup.webView.get());
    });

    // The opener closes first, yet the page it opened still reports it as its original opener.
    openerWebView = nullptr;
    test->waitUntil([&] {
        for (auto& event : test->bidiEvents("browsingContext.contextDestroyed"_s)) {
            if (event->getString("context"_s) == openerHandle)
                return true;
        }
        return false;
    });
    test->m_bidiMessages.clear();
    popup.webView = nullptr;
    test->waitUntil([&] {
        return !test->bidiEvents("browsingContext.contextDestroyed"_s).isEmpty();
    });
    waitForEventsAlreadySentByUIProcess(*test);
    auto destroyedEvents = test->bidiEvents("browsingContext.contextDestroyed"_s);
    g_assert_cmpuint(destroyedEvents.size(), ==, 1);
    g_assert_true(destroyedEvents[0]->getString("context"_s) != openerHandle);
    g_assert_true(destroyedEvents[0]->getString("originalOpener"_s) == openerHandle);
}

#endif

static void testAutomationSessionRequestSession(AutomationTest* test, gconstpointer)
{
    auto sessionID = makeUTF8CString(createVersion4UUIDString());
    // WebKitAutomationSession::automation-started is never emitted if automation is not enabled.
    g_assert_false(webkit_web_context_is_automation_allowed(test->m_webContext.get()));
#if ENABLE(2022_GLIB_API)
    // Network session for automation is nullptr if automation is not enabled.
    g_assert_null(webkit_web_context_get_network_session_for_automation(test->m_webContext.get()));
#endif
    auto* session = test->requestSession(sessionID);
    g_assert_null(session);

    webkit_web_context_set_automation_allowed(test->m_webContext.get(), TRUE);
    g_assert_true(webkit_web_context_is_automation_allowed(test->m_webContext.get()));
#if ENABLE(2022_GLIB_API)
    auto* networkSession = webkit_web_context_get_network_session_for_automation(test->m_webContext.get());
    g_assert_nonnull(networkSession);
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(networkSession));
    g_assert_true(webkit_network_session_is_ephemeral(networkSession));
    g_assert_false(networkSession == test->m_networkSession.get());
#endif

    // There can't be more than one context with automation enabled
    GRefPtr<WebKitWebContext> otherContext = adoptGRef(webkit_web_context_new());
    Test::removeLogFatalFlag(G_LOG_LEVEL_WARNING);
    webkit_web_context_set_automation_allowed(otherContext.get(), TRUE);
    Test::addLogFatalFlag(G_LOG_LEVEL_WARNING);
    g_assert_false(webkit_web_context_is_automation_allowed(otherContext.get()));

    session = test->requestSession(sessionID);
    ASSERT_CMP_CSTRING(webkit_automation_session_get_id(session), ==, sessionID);
    g_assert_cmpuint(test->m_target.id, >, 0);
    ASSERT_CMP_CSTRING(test->m_target.name, ==, sessionID);
    g_assert_false(test->m_target.isPaired);

    // Will fail to create a browsing context when not creating a web view (or not handling the signal).
    g_assert_false(test->createTopLevelBrowsingContext(nullptr));

    // Will also fail if the web view is not controlled by automation.
    auto webView = test->createWebView();
    g_assert_false(webkit_web_view_is_controlled_by_automation(webView.get()));
    g_assert_false(test->createTopLevelBrowsingContext(webView.get()));
#if ENABLE(2022_GLIB_API)
    g_assert_false(webkit_web_view_get_network_session(webView.get()) == networkSession);
#endif

    // And will work with a proper web view.
    webView = test->createWebView("is-controlled-by-automation", TRUE, nullptr);
    g_assert_true(webkit_web_view_is_controlled_by_automation(webView.get()));
    g_assert_cmpuint(webkit_web_view_get_automation_presentation_type(webView.get()), ==, WEBKIT_AUTOMATION_BROWSING_CONTEXT_PRESENTATION_WINDOW);
#if ENABLE(2022_GLIB_API)
    g_assert_true(webkit_web_view_get_network_session(webView.get()) == networkSession);
#endif
    g_assert_true(test->createTopLevelBrowsingContext(webView.get()));
#if ENABLE(WEBDRIVER_BIDI)
    auto topLevelBrowsingContext = test->browsingContextHandleFromLastResponse();
    verifyIframeRealmEnumeration(*test, webView.get(), topLevelBrowsingContext);
#endif

    auto newWebViewInWindow = test->createWebView(
        "is-controlled-by-automation", TRUE,
#if ENABLE(2022_GLIB_API)
        // Check also here that network session property is ignored when is-controlled-by-automation is true.
        "network-session", test->m_networkSession.get(),
#endif
        nullptr);
    g_assert_true(webkit_web_view_is_controlled_by_automation(newWebViewInWindow.get()));
    g_assert_cmpuint(webkit_web_view_get_automation_presentation_type(newWebViewInWindow.get()), ==, WEBKIT_AUTOMATION_BROWSING_CONTEXT_PRESENTATION_WINDOW);
#if ENABLE(2022_GLIB_API)
    g_assert_true(webkit_web_view_get_network_session(newWebViewInWindow.get()) == networkSession);
#endif
    g_assert_true(test->createNewWindow(newWebViewInWindow.get()));

    auto newWebViewInTab = test->createWebView(
        "is-controlled-by-automation", TRUE,
        "automation-presentation-type", WEBKIT_AUTOMATION_BROWSING_CONTEXT_PRESENTATION_TAB,
        nullptr);
    g_assert_true(webkit_web_view_is_controlled_by_automation(newWebViewInTab.get()));
    g_assert_cmpuint(webkit_web_view_get_automation_presentation_type(newWebViewInTab.get()), ==, WEBKIT_AUTOMATION_BROWSING_CONTEXT_PRESENTATION_TAB);
    g_assert_true(test->createNewTab(newWebViewInTab.get()));

    checkNavigationCommandsAwaitTheirOwnNavigation(test);
    checkCloseWindowWaitsForThePageToClose(test);

    webkit_web_context_set_automation_allowed(test->m_webContext.get(), FALSE);
}

static void testAutomationSessionApplicationInfo(Test* test, gconstpointer)
{
    WebKitApplicationInfo* info = webkit_application_info_new();
    g_assert_cmpstr(webkit_application_info_get_name(info), ==, g_get_prgname());
    webkit_application_info_set_name(info, "WebKitGTKBrowser");
    g_assert_cmpstr(webkit_application_info_get_name(info), ==, "WebKitGTKBrowser");
    webkit_application_info_set_name(info, nullptr);
    g_assert_cmpstr(webkit_application_info_get_name(info), ==, g_get_prgname());

    guint64 major, minor, micro;
    webkit_application_info_get_version(info, &major, nullptr, nullptr);
    g_assert_cmpuint(major, ==, 0);
    webkit_application_info_set_version(info, 1, 2, 3);
    webkit_application_info_get_version(info, &major, &minor, &micro);
    g_assert_cmpuint(major, ==, 1);
    g_assert_cmpuint(minor, ==, 2);
    g_assert_cmpuint(micro, ==, 3);

    webkit_application_info_unref(info);
}


static void serverCallback(SoupServer* server, SoupServerMessage* message, const char* path, GHashTable*, gpointer)
{
    if (soup_server_message_get_method(message) != SOUP_METHOD_GET) {
        soup_server_message_set_status(message, SOUP_STATUS_NOT_IMPLEMENTED, nullptr);
        return;
    }

    if (g_str_equal(path, "/stall")) {
        // Never answered, so a load of it stays in flight until another load replaces it.
        s_stalledLoadWasRequested = true;
        soup_server_pause_message(server, message);
        return;
    }

    if (g_str_equal(path, "/slow-replacement")) {
        // Held until the test answers it, so that the document it replaces stays active meanwhile.
        soup_server_pause_message(server, message);
        s_heldReplacementRequest = message;
        return;
    }

    if (g_str_equal(path, "/slow-image") || g_str_equal(path, "/slow-script")) {
        // Answered after a delay, which keeps the document embedding it loading meanwhile; a script also keeps
        // it parsing.
        soup_server_pause_message(server, message);
        g_timeout_add(500, [](gpointer userData) -> gboolean {
            auto* message = static_cast<SoupServerMessage*>(userData);
            if (g_str_has_suffix(g_uri_get_path(soup_server_message_get_uri(message)), "/slow-script"))
                s_slowScriptWasServed = true;
            soup_server_message_set_status(message, SOUP_STATUS_NOT_FOUND, nullptr);
            soup_server_unpause_message(kServer->soupServer(), message);
            return G_SOURCE_REMOVE;
        }, message);
        return;
    }

    const char* html = "<p>target</p>";
    if (g_str_equal(path, "/nested-frames"))
        html = "<iframe id='outer' srcdoc=\"<iframe srcdoc='<p>inner</p>'></iframe>\"></iframe>";
    else if (g_str_equal(path, "/cached-nested-frames"))
        html = "<script>addEventListener('pageshow', event => { if (event.persisted) document.title = 'restored'; });</script><iframe id='outer' srcdoc=\"<iframe srcdoc='<p>inner</p>'></iframe>\"></iframe>";
    else if (g_str_equal(path, "/iframe-realm-enumeration.html"))
        html = "<!doctype html><iframe src='/iframe.html'></iframe>";
    else if (g_str_equal(path, "/iframe-realm-lifecycle.html"))
        html = "<!doctype html><iframe src='/initial-iframe.html'></iframe>";
    else if (g_str_equal(path, "/iframe.html"))
        html = "<!doctype html><p>iframe document</p>";
    else if (g_str_equal(path, "/initial-iframe.html"))
        html = "<!doctype html><script>window.realmIsReady = true;</script><p>iframe document</p>";
    else if (g_str_equal(path, "/replacement-iframe.html"))
        html = "<!doctype html><script>window.realmIsReady = true;</script><iframe srcdoc=\"<iframe srcdoc='<p>inner</p>'></iframe>\"></iframe>";
    else if (g_str_equal(path, "/fragment-while-loading"))
        html = "<img src='/slow-image'><script>history.pushState(null, '', '#changed');</script>";
    else if (g_str_equal(path, "/anchor-while-parsing"))
        html = "<script>location.hash = 'changed';</script><script src='/slow-script'></script><p>parsed</p>";
    else if (g_str_equal(path, "/slow-image-page"))
        html = "<img src='/slow-image'>";
    else if (g_str_equal(path, "/slow-script-page"))
        html = "<script src='/slow-script'></script><p>parsed</p>";
    auto* responseHeaders = soup_server_message_get_response_headers(message);
    if (g_str_equal(path, "/preload-process-swap.html")) {
        soup_message_headers_append(responseHeaders, "Cross-Origin-Opener-Policy", "same-origin");
        soup_message_headers_append(responseHeaders, "Cross-Origin-Embedder-Policy", "require-corp");
    }
    soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
    soup_message_headers_set_content_type(responseHeaders, "text/html", nullptr);
    auto* responseBody = soup_server_message_get_response_body(message);
    soup_message_body_append(responseBody, SOUP_MEMORY_COPY, html, strlen(html));
    soup_message_body_complete(responseBody);
}

void beforeAll()
{
    g_setenv("WEBKIT_INSPECTOR_SERVER", "127.0.0.1:2229", TRUE);

    kServer = new WebKitTestServer();
    kServer->run(serverCallback);

    GRefPtr<GSocketListener> listener = adoptGRef(g_socket_listener_new());
    s_unreachablePort = g_socket_listener_add_any_inet_port(listener.get(), nullptr, nullptr);
    g_assert_cmpuint(s_unreachablePort, !=, 0);
    g_socket_listener_close(listener.get());

#if ENABLE(WEBDRIVER_BIDI)
    AutomationTest::add("WebKitAutomationSession", "bidi-preload-script-scope", testBidiPreloadScriptScope);
    AutomationTest::add("WebKitAutomationSession", "bidi-call-function-navigation-cancels-pending-command", testBidiCallFunctionNavigationCancelsPendingCommand);
    AutomationTest::add("WebKitAutomationSession", "bidi-context-destroyed-reports-subtree", testBidiContextDestroyedReportsSubtree);
    AutomationTest::add("WebKitAutomationSession", "bidi-context-destroyed-reports-closed-original-opener", testBidiContextDestroyedReportsClosedOriginalOpener);
#if OS(LINUX)
    AutomationTest::add("WebKitAutomationSession", "bidi-preload-script-first-document-across-processes", testBidiPreloadScriptFirstDocumentAcrossProcesses);
    AutomationTest::add("WebKitAutomationSession", "bidi-iframe-realm-destroyed-when-iframe-process-terminates", testBidiIframeRealmDestroyedWhenIframeProcessTerminates);
#endif
#endif

    AutomationTest::add("WebKitAutomationSession", "request-session", testAutomationSessionRequestSession);
    Test::add("WebKitAutomationSession", "application-info", testAutomationSessionApplicationInfo);
}

void afterAll()
{
    delete kServer;
    g_unsetenv("WEBKIT_INSPECTOR_SERVER");
}
