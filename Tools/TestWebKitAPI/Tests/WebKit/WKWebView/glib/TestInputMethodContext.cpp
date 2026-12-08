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
#include "WebViewTest.h"
#include <algorithm>
#include <libsoup/soup.h>
#include <wtf/glib/GSpanExtras.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/text/UTF8CStringView.h>

#if PLATFORM(GTK)
#include <WebKit/GtkVersioning.h>
#if USE(GTK4)
#include <webkit/WebKitWebViewBaseInternal.h>
using PlatformEventKey = GdkEvent;
#else
using PlatformEventKey = GdkEventKey;
#endif
#elif PLATFORM(WPE)
using PlatformEventKey = void;
#endif

struct MockCursorArea {
    int x;
    int y;
    int width;
    int height;
};

typedef struct _WebKitInputMethodContextMock {
    WebKitInputMethodContext parent;

    bool enabled;
    GString* preedit;
    bool commitNextCharacter;
    // Offset of the input method caret inside the preedit, or -1 for the end of the preedit.
    // Counted in code points, as input methods count it.
    int preeditCursorOffset;
    // End of the underline under the preedit, or -1 for the end of the preedit. Counted in code points too.
    int preeditUnderlineEnd;
    char* surroundingText;
    unsigned surroundingCursorIndex;
    unsigned surroundingSelectionIndex;
    MockCursorArea cursorArea;
    unsigned focusInCount;
    unsigned focusOutCount;
    unsigned cursorAreaCount;
    unsigned surroundingCount;
    unsigned resetCount;
#if ENABLE(WPE_PLATFORM)
    bool usingWPEPlatformAPI;
#endif
} WebKitInputMethodContextMock;

typedef struct _WebKitInputMethodContextMockClass {
    WebKitInputMethodContextClass parent;
} WebKitInputMethodContextMockClass;

G_DEFINE_TYPE(WebKitInputMethodContextMock, webkit_input_method_context_mock, WEBKIT_TYPE_INPUT_METHOD_CONTEXT)

static const char* testHTML = "<html><body><textarea id='editable' rows='3', cols='50' onkeydown='logKeyDown()' onkeyup='logKeyUp()' onkeypress='logKeyPress()'></textarea><script>"
    "var input = document.getElementById('editable');"
    "input.addEventListener('compositionstart', logCompositionEvent);"
    "input.addEventListener('compositionupdate', logCompositionEvent);"
    "input.addEventListener('compositionend', logCompositionEvent);"
    "function logCompositionEvent(event) { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : event.type, 'data' : event.data }) }"
    "function logKeyDown() { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : 'keyDown', 'keyCode' : event.keyCode, 'key' : event.key, 'isComposing' : event.isComposing }) }"
    "function logKeyUp() { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : 'keyUp', 'keyCode' : event.keyCode, 'key' : event.key, 'isComposing' : event.isComposing }) }"
    "function logKeyPress() { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : 'keyPress', 'keyCode' : event.keyCode }) }"
    "</script></body></html>";

static void webkitInputMethodContextMockFinalize(GObject* object)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(object);
    if (mock->preedit) {
        g_string_free(mock->preedit, TRUE);
        mock->preedit = nullptr;
    }
    g_clear_pointer(&mock->surroundingText, g_free);
    G_OBJECT_CLASS(webkit_input_method_context_mock_parent_class)->finalize(object);
}

static void webkitInputMethodContextMockGetPreedit(WebKitInputMethodContext* context, char** text, GList** underlines, guint* cursorOffset)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(context);
    if (text)
        *text = mock->preedit ? g_strdup(mock->preedit->str) : g_strdup("");
    unsigned length = mock->preedit ? g_utf8_strlen(mock->preedit->str, mock->preedit->len) : 0;
    if (underlines)
        *underlines = mock->preedit ? g_list_prepend(*underlines, webkit_input_method_underline_new(0, mock->preeditUnderlineEnd < 0 ? length : std::min<unsigned>(mock->preeditUnderlineEnd, length))) : nullptr;
    if (cursorOffset) {
        if (!mock->preedit)
            *cursorOffset = 0;
        else if (mock->preeditCursorOffset < 0)
            *cursorOffset = length;
        else
            *cursorOffset = std::min<unsigned>(mock->preeditCursorOffset, length);
    }
}

static gboolean webkitInputMethodContextMockFilterKeyEvent(WebKitInputMethodContext* context, PlatformEventKey* keyEvent)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(context);
    if (!mock->enabled)
        return FALSE;

#if PLATFORM(GTK)
#if USE(GTK4)
    auto* event = reinterpret_cast<KeyEvent*>(keyEvent);
    unsigned keyval = event->keyval;
    auto state = static_cast<GdkModifierType>(event->modifiers);
    bool isKeyPress = event->type == GDK_KEY_PRESS;
#else
    GdkModifierType state;
    guint keyval;
    if (!gdk_event_get_state(reinterpret_cast<GdkEvent*>(keyEvent), &state) || !gdk_event_get_keyval(reinterpret_cast<GdkEvent*>(keyEvent), &keyval))
        return FALSE;
    bool isKeyPress = gdk_event_get_event_type(reinterpret_cast<GdkEvent*>(keyEvent)) == GDK_KEY_PRESS;
#endif
    gunichar character = gdk_keyval_to_unicode(keyval);
    bool isControl = state & GDK_CONTROL_MASK;
    bool isShift = state & GDK_SHIFT_MASK;
#elif PLATFORM(WPE)
    uint32_t keyval = 0;
    bool isKeyPress = false;
    gunichar character = 0;
    bool isControl = false;
    bool isShift = false;
#if ENABLE(WPE_PLATFORM)
    if (mock->usingWPEPlatformAPI) {
        auto* wpeKeyEvent = static_cast<WPEEvent*>(keyEvent);
        keyval = wpe_event_keyboard_get_keyval(wpeKeyEvent);
        isKeyPress = wpe_event_get_event_type(wpeKeyEvent) == WPE_EVENT_KEYBOARD_KEY_DOWN;
        character = wpe_keyval_to_unicode(keyval);
        auto state = wpe_event_get_modifiers(wpeKeyEvent);
        isControl = state & WPE_MODIFIER_KEYBOARD_CONTROL;
        isShift = state & WPE_MODIFIER_KEYBOARD_SHIFT;
    } else
#endif
    {
#if USE(LIBWPE)
        struct wpe_input_keyboard_event* wpeKeyEvent = static_cast<struct wpe_input_keyboard_event*>(keyEvent);
        keyval = wpeKeyEvent->key_code;
        isKeyPress = wpeKeyEvent->pressed;
        character = wpe_key_code_to_unicode(keyval);
        isControl = wpeKeyEvent->modifiers & wpe_input_keyboard_modifier_control;
        isShift = wpeKeyEvent->modifiers & wpe_input_keyboard_modifier_shift;
#endif
    }
#endif
    bool isComposeEnd = (keyval == KEY(space) || keyval == KEY(Return) || keyval == KEY(ISO_Enter));

    if (isKeyPress && mock->commitNextCharacter) {
        char buffer[6];
        auto length = g_unichar_to_utf8(character, buffer);
        buffer[length] = '\0';
        g_signal_emit_by_name(context, "committed", buffer, nullptr);
        mock->commitNextCharacter = false;

        return TRUE;
    }

    if (!mock->preedit) {
        if (isKeyPress && isControl && isShift && keyval == KEY(w)) {
            mock->preedit = g_string_new("w");
            g_signal_emit_by_name(context, "preedit-started", nullptr);
            g_signal_emit_by_name(context, "preedit-changed", nullptr);

            return TRUE;
        }

        return FALSE;
    }

    if (keyval == KEY(Escape)) {
        g_string_free(mock->preedit, TRUE);
        mock->preedit = nullptr;
        g_signal_emit_by_name(context, "preedit-changed", nullptr);
        g_signal_emit_by_name(context, "preedit-finished", nullptr);

        return TRUE;
    }

    if (keyval == KEY(BackSpace)) {
        if (!isKeyPress)
            return FALSE;

        // Make the preedit shorter, but keep the "w" that started it.
        if (mock->preedit->len > 1) {
            g_string_truncate(mock->preedit, mock->preedit->len - 1);
            g_signal_emit_by_name(context, "preedit-changed", nullptr);
        }

        return TRUE;
    }

    if (isComposeEnd) {
        if (!g_strcmp0(mock->preedit->str, "wgtk"))
            g_signal_emit_by_name(context, "committed", "WebKitGTK", nullptr);
        else if (!g_strcmp0(mock->preedit->str, "wwpe"))
            g_signal_emit_by_name(context, "committed", "WPEWebKit", nullptr);
        else
            g_signal_emit_by_name(context, "committed", mock->preedit->str + 1, nullptr);

        g_string_free(mock->preedit, TRUE);
        mock->preedit = nullptr;
        g_signal_emit_by_name(context, "preedit-changed", nullptr);
        g_signal_emit_by_name(context, "preedit-finished", nullptr);

        return TRUE;
    }

    if (isKeyPress) {
        g_string_append_unichar(mock->preedit, character);
        g_signal_emit_by_name(context, "preedit-changed", nullptr);

        return TRUE;
    }

    return FALSE;
}

static void webkitInputMethodContextMockNotifyFocusIn(WebKitInputMethodContext* context)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(context);
    mock->enabled = true;
    mock->focusInCount++;
}

static void webkitInputMethodContextMockNotifyFocusOut(WebKitInputMethodContext* context)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(context);
    mock->enabled = false;
    mock->focusOutCount++;
}

static void webkitInputMethodContextMockNotifyCursorArea(WebKitInputMethodContext* context, int x, int y, int width, int height)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(context);
    mock->cursorArea = { x, y, width, height };
    mock->cursorAreaCount++;
}

static void webkitInputMethodContextMockNotifySurrounding(WebKitInputMethodContext* context, const gchar *text, unsigned length, unsigned cursorIndex, unsigned selectionIndex)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(context);
    g_clear_pointer(&mock->surroundingText, g_free);

    if (!mock->preedit && cursorIndex >= 3 && text[cursorIndex - 3] == ':' && text[cursorIndex - 2] == '-' && text[cursorIndex - 1] == ')') {
        g_signal_emit_by_name(context, "delete-surrounding", -3, 3, nullptr);
        g_signal_emit_by_name(context, "committed", "😀️", nullptr);
    }
    mock->surroundingText = g_strndup(text, length);
    mock->surroundingCursorIndex = cursorIndex;
    mock->surroundingSelectionIndex = selectionIndex;
    mock->surroundingCount++;
}

static void webkitInputMethodContextMockReset(WebKitInputMethodContext* context)
{
    auto* mock = reinterpret_cast<WebKitInputMethodContextMock*>(context);
    mock->resetCount++;
    if (!mock->preedit)
        return;

    g_string_free(mock->preedit, TRUE);
    mock->preedit = nullptr;
    g_clear_pointer(&mock->surroundingText, g_free);
    mock->surroundingCursorIndex = 0;
    mock->surroundingSelectionIndex = 0;

    g_signal_emit_by_name(context, "preedit-changed", nullptr);
    g_signal_emit_by_name(context, "preedit-finished", nullptr);
}

#if ENABLE(WPE_PLATFORM)
static void webkitInputMethodContextMockSetInUsingWPEPlatformAPI(WebKitInputMethodContextMock* mock)
{
    mock->usingWPEPlatformAPI = true;
}
#endif

static void webkit_input_method_context_mock_class_init(WebKitInputMethodContextMockClass* klass)
{
    GObjectClass* objectClass = G_OBJECT_CLASS(klass);
    objectClass->finalize = webkitInputMethodContextMockFinalize;

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_CLASS(klass);
    imClass->get_preedit = webkitInputMethodContextMockGetPreedit;
    imClass->filter_key_event = webkitInputMethodContextMockFilterKeyEvent;
    imClass->notify_focus_in = webkitInputMethodContextMockNotifyFocusIn;
    imClass->notify_focus_out = webkitInputMethodContextMockNotifyFocusOut;
    imClass->notify_cursor_area = webkitInputMethodContextMockNotifyCursorArea;
    imClass->notify_surrounding = webkitInputMethodContextMockNotifySurrounding;
    imClass->reset = webkitInputMethodContextMockReset;
}

static void webkit_input_method_context_mock_init(WebKitInputMethodContextMock* mock)
{
    mock->preeditCursorOffset = -1;
    mock->preeditUnderlineEnd = -1;
}

class InputMethodTest: public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(InputMethodTest);

    struct Event {
        enum class Type { KeyDown, KeyPress, KeyUp, CompositionStart, CompositionUpdate, CompositionEnd };

        explicit Event(Type type)
            : type(type)
        {
        }

        Type type;
        UTF8CString data;
        unsigned keyCode;
        UTF8CString key;
        bool isComposing;
    };

#if ENABLE(2022_GLIB_API)
    static void imEventCallback(WebKitUserContentManager*, JSCValue* result, InputMethodTest* test)
    {
        test->imEvent(result);
    }
#else
    static void imEventCallback(WebKitUserContentManager*, WebKitJavascriptResult* result, InputMethodTest* test)
    {
        test->imEvent(webkit_javascript_result_get_js_value(result));
    }
#endif

    InputMethodTest()
        : m_context(adoptGRef(static_cast<WebKitInputMethodContextMock*>(g_object_new(webkit_input_method_context_mock_get_type(), nullptr))))
    {
#if ENABLE(WPE_PLATFORM)
        if (m_display)
            webkitInputMethodContextMockSetInUsingWPEPlatformAPI(m_context.get());
#endif
        WebViewTest::showInWindow();
#if PLATFORM(GTK)
        auto* defaultContext = webkit_web_view_get_input_method_context(m_webView.get());
        g_assert_true(WEBKIT_IS_INPUT_METHOD_CONTEXT(defaultContext));
        assertObjectIsDeletedWhenTestFinishes(G_OBJECT(defaultContext));
#elif PLATFORM(WPE)
#if ENABLE(WPE_PLATFORM)
        if (m_display) {
            auto* defaultContext = webkit_web_view_get_input_method_context(m_webView.get());
            g_assert_true(WEBKIT_IS_INPUT_METHOD_CONTEXT(defaultContext));
            assertObjectIsDeletedWhenTestFinishes(G_OBJECT(defaultContext));
        } else
            g_assert_null(webkit_web_view_get_input_method_context(m_webView.get()));
#else
        g_assert_null(webkit_web_view_get_input_method_context(m_webView.get()));
#endif
#endif
        assertObjectIsDeletedWhenTestFinishes(G_OBJECT(m_context.get()));
        webkit_web_view_set_input_method_context(m_webView.get(), WEBKIT_INPUT_METHOD_CONTEXT(m_context.get()));
        g_assert_true(webkit_web_view_get_input_method_context(m_webView.get()) == WEBKIT_INPUT_METHOD_CONTEXT(m_context.get()));

#if !ENABLE(2022_GLIB_API)
        webkit_user_content_manager_register_script_message_handler(m_userContentManager.get(), "imEvent");
#else
        webkit_user_content_manager_register_script_message_handler(m_userContentManager.get(), "imEvent", nullptr);
#endif
        g_signal_connect(m_userContentManager.get(), "script-message-received::imEvent", G_CALLBACK(imEventCallback), this);
        g_signal_connect_swapped(m_context.get(), "notify::input-purpose", G_CALLBACK(contentTypeNotifiedCallback), this);
        g_signal_connect_swapped(m_context.get(), "notify::input-hints", G_CALLBACK(contentTypeNotifiedCallback), this);
    }

    static void contentTypeNotifiedCallback(InputMethodTest* test)
    {
        test->m_contentTypeNotificationCount++;
    }

    ~InputMethodTest()
    {
#if !ENABLE(2022_GLIB_API)
        webkit_user_content_manager_unregister_script_message_handler(m_userContentManager.get(), "imEvent");
#else
        webkit_user_content_manager_unregister_script_message_handler(m_userContentManager.get(), "imEvent", nullptr);
#endif
        g_signal_handlers_disconnect_by_data(m_userContentManager.get(), this);
        g_signal_handlers_disconnect_by_data(m_context.get(), this);
    }

    void imEvent(JSCValue* jsEvent)
    {
        g_assert_true(jsc_value_is_object(jsEvent));

        GRefPtr<JSCValue> value = adoptGRef(jsc_value_object_get_property(jsEvent, "type"));
        g_assert_true(jsc_value_is_string(value.get()));
        GUniquePtr<char> strValue(jsc_value_to_string(value.get()));
        if (!g_strcmp0(strValue.get(), "keyDown")) {
            InputMethodTest::Event event(InputMethodTest::Event::Type::KeyDown);
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "keyCode"));
            g_assert_true(jsc_value_is_number(value.get()));
            event.keyCode = jsc_value_to_int32(value.get());
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "key"));
            g_assert_true(jsc_value_is_string(value.get()));
            strValue.reset(jsc_value_to_string(value.get()));
            event.key = UTF8CString::unsafeFromUTF8(strValue.get());
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "isComposing"));
            g_assert_true(jsc_value_is_boolean(value.get()));
            event.isComposing = jsc_value_to_boolean(value.get());
            m_events.append(WTF::move(event));
        } else if (!g_strcmp0(strValue.get(), "keyPress")) {
            InputMethodTest::Event event(InputMethodTest::Event::Type::KeyPress);
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "keyCode"));
            g_assert_true(jsc_value_is_number(value.get()));
            event.keyCode = jsc_value_to_int32(value.get());
            m_events.append(WTF::move(event));
        } else if (!g_strcmp0(strValue.get(), "keyUp")) {
            InputMethodTest::Event event(InputMethodTest::Event::Type::KeyUp);
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "keyCode"));
            g_assert_true(jsc_value_is_number(value.get()));
            event.keyCode = jsc_value_to_int32(value.get());
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "key"));
            g_assert_true(jsc_value_is_string(value.get()));
            strValue.reset(jsc_value_to_string(value.get()));
            event.key = UTF8CString::unsafeFromUTF8(strValue.get());
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "isComposing"));
            g_assert_true(jsc_value_is_boolean(value.get()));
            event.isComposing = jsc_value_to_boolean(value.get());
            m_events.append(WTF::move(event));
        } else if (!g_strcmp0(strValue.get(), "compositionstart")) {
            InputMethodTest::Event event(InputMethodTest::Event::Type::CompositionStart);
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "data"));
            g_assert_true(jsc_value_is_string(value.get()));
            strValue.reset(jsc_value_to_string(value.get()));
            event.data = UTF8CString::unsafeFromUTF8(strValue.get());
            m_events.append(WTF::move(event));
        } else if (!g_strcmp0(strValue.get(), "compositionupdate")) {
            InputMethodTest::Event event(InputMethodTest::Event::Type::CompositionUpdate);
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "data"));
            g_assert_true(jsc_value_is_string(value.get()));
            strValue.reset(jsc_value_to_string(value.get()));
            event.data = UTF8CString::unsafeFromUTF8(strValue.get());
            m_events.append(WTF::move(event));
        } else if (!g_strcmp0(strValue.get(), "compositionend")) {
            InputMethodTest::Event event(InputMethodTest::Event::Type::CompositionEnd);
            value = adoptGRef(jsc_value_object_get_property(jsEvent, "data"));
            g_assert_true(jsc_value_is_string(value.get()));
            strValue.reset(jsc_value_to_string(value.get()));
            event.data = UTF8CString::unsafeFromUTF8(strValue.get());
            m_events.append(WTF::move(event));
        }

        if (m_events.size() == m_eventsExpected)
            g_main_loop_quit(m_mainLoop);
    }

    void waitUntilInputMethodEnabled()
    {
        if (m_context->enabled)
            return;

        g_idle_add([](gpointer userData) -> gboolean {
            auto* test = static_cast<InputMethodTest*>(userData);
            if (test->m_context->enabled) {
                test->quitMainLoop();
                return FALSE;
            }

            return TRUE;
        }, this);
        g_main_loop_run(m_mainLoop);
        g_assert_true(m_context->enabled);
    }

    // A request for the surrounding text, and how it ended.
    struct StateRequest {
        unsigned callbackCount { 0 };
        GUniquePtr<char> text;
        unsigned cursorIndex { 0 };
        unsigned selectionIndex { 0 };
        GUniquePtr<GError> error;
    };

    void requestState(GCancellable* cancellable = nullptr)
    {
        m_stateRequests.append(makeUniqueWithoutFastMallocCheck<StateRequest>());
        webkit_input_method_context_request_surrounding(WEBKIT_INPUT_METHOD_CONTEXT(m_context.get()), cancellable, [](GObject* context, GAsyncResult* result, gpointer userData) {
            auto* request = static_cast<StateRequest*>(userData);
            request->callbackCount++;
            GUniqueOutPtr<char> text;
            GUniqueOutPtr<GError> error;
            if (webkit_input_method_context_request_surrounding_finish(WEBKIT_INPUT_METHOD_CONTEXT(context), result, &text.outPtr(), &request->cursorIndex, &request->selectionIndex, &error.outPtr()))
                request->text.reset(text.release());
            else
                request->error.reset(error.release());
        }, m_stateRequests.last().get());
    }

    // Waits until the oldest request not waited for yet has ended.
    StateRequest& waitForStateRequest()
    {
        g_assert_cmpuint(m_nextStateRequest, <, m_stateRequests.size());
        auto& request = *m_stateRequests[m_nextStateRequest++];
        for (unsigned i = 0; i < 150 && !request.callbackCount; ++i)
            runMainLoopWithTimeout(20);
        g_assert_cmpuint(request.callbackCount, ==, 1);
        return request;
    }

    void waitForStateRequestToFail(int code)
    {
        auto& request = waitForStateRequest();
        g_assert_error(request.error.get(), G_IO_ERROR, code);
    }

    void assertStateRequestsEndedOnce()
    {
        g_assert_cmpuint(m_nextStateRequest, ==, m_stateRequests.size());
        for (auto& request : m_stateRequests)
            g_assert_cmpuint(request->callbackCount, ==, 1);
        m_stateRequests.clear();
        m_nextStateRequest = 0;
    }

    void focusEditableAndWaitUntilInputMethodEnabled()
    {
        g_assert_false(m_context->enabled);
        runJavaScriptAndWaitUntilFinished("document.getElementById('editable').focus()", nullptr);
        waitUntilInputMethodEnabled();
    }

    void waitUntilInputMethodDisabled()
    {
        if (!m_context->enabled)
            return;

        g_idle_add([](gpointer userData) -> gboolean {
            auto* test = static_cast<InputMethodTest*>(userData);
            if (!test->m_context->enabled) {
                test->quitMainLoop();
                return FALSE;
            }

            return TRUE;
        }, this);
        g_main_loop_run(m_mainLoop);
        g_assert_false(m_context->enabled);
    }

    void unfocusEditableAndWaitUntilInputMethodDisabled()
    {
        g_assert_true(m_context->enabled);
        runJavaScriptAndWaitUntilFinished("document.getElementById('editable').blur()", nullptr);
        waitUntilInputMethodDisabled();
    }

    // When an element is blurred, WebPage::setInputMethodState() doesn't reset the input method state
    // right away: WebPage::elementDidBlur() does it in the next run loop iteration, unless an element
    // gets the focus in the meantime. The result of a script run after that is received after the reset.
    void waitForPendingInputMethodResetAfterBlur()
    {
        runJavaScriptAndWaitUntilFinished("void 0", nullptr);
    }

#if ENABLE(WPE_PLATFORM)
    void setViewFocused(bool focused)
    {
        auto* view = webkit_web_view_get_wpe_view(m_webView.get());
        if (focused)
            wpe_view_focus_in(view);
        else
            wpe_view_focus_out(view);
        assertJavaScriptBecomesTrue(focused ? "document.hasFocus()" : "!document.hasFocus()");
        // The page gets a blur event when the view loses the focus.
        if (!focused)
            waitForPendingInputMethodResetAfterBlur();
    }
#endif

    void resetEditable()
    {
        runJavaScriptAndWaitUntilFinished("document.getElementById('editable').value = ''", nullptr);
        m_events.clear();
    }

    GUniquePtr<char> editableValue()
    {
        auto* jsResult = runJavaScriptAndWaitUntilFinished("document.getElementById('editable').value", nullptr);
        return GUniquePtr<char>(WebViewTest::javascriptResultToCString(jsResult));
    }

    GUniquePtr<char> editableTextContent()
    {
        auto* jsResult = runJavaScriptAndWaitUntilFinished("document.getElementById('editable').textContent", nullptr);
        return GUniquePtr<char>(WebViewTest::javascriptResultToCString(jsResult));
    }

    void deleteSurrounding(int offset, unsigned characterCount)
    {
        g_signal_emit_by_name(m_context.get(), "delete-surrounding", offset, characterCount, nullptr);
    }

    unsigned editableSelectionStart()
    {
        auto* jsResult = runJavaScriptAndWaitUntilFinished("document.getElementById('editable').selectionStart", nullptr);
        return WebViewTest::javascriptResultToNumber(jsResult);
    }

    unsigned editableSelectionEnd()
    {
        auto* jsResult = runJavaScriptAndWaitUntilFinished("document.getElementById('editable').selectionEnd", nullptr);
        return WebViewTest::javascriptResultToNumber(jsResult);
    }

    void keyStrokeAndWaitForEvents(unsigned keyval, unsigned eventsCount, OptionSet<Modifiers> modifiers = OptionSet<Modifiers>())
    {
        m_eventsExpected = eventsCount;
        keyStroke(keyval, modifiers);
        g_main_loop_run(m_mainLoop);
        m_eventsExpected = 0;
    }

    void keyStrokeHandledByInputMethodAndWaitForEvents(unsigned keyval, unsigned eventsCount)
    {
        m_context->commitNextCharacter = true;
        keyStrokeAndWaitForEvents(keyval, eventsCount);
        m_context->commitNextCharacter = false;
    }

    void clickAndWaitForEvents(unsigned eventsCount)
    {
        m_eventsExpected = eventsCount;
        clickMouseButton(0, 0);
        g_main_loop_run(m_mainLoop);
        m_eventsExpected = 0;
    }

    WebKitInputPurpose purpose() const
    {
        return webkit_input_method_context_get_input_purpose(WEBKIT_INPUT_METHOD_CONTEXT(m_context.get()));
    }

    WebKitInputHints hints() const
    {
        return webkit_input_method_context_get_input_hints(WEBKIT_INPUT_METHOD_CONTEXT(m_context.get()));
    }

    WebKitInputEnterKeyHint enterKeyHint() const
    {
        return webkit_input_method_context_get_enter_key_hint(WEBKIT_INPUT_METHOD_CONTEXT(m_context.get()));
    }

    const char* surroundingText() const
    {
        return m_context->surroundingText;
    }

    unsigned surroundingCursorIndex() const
    {
        return m_context->surroundingCursorIndex;
    }

    unsigned surroundingSelectionIndex() const
    {
        return m_context->surroundingSelectionIndex;
    }

    MockCursorArea cursorArea() const
    {
        return m_context->cursorArea;
    }

    unsigned cursorAreaCount() const
    {
        return m_context->cursorAreaCount;
    }

    unsigned surroundingCount() const
    {
        return m_context->surroundingCount;
    }

    unsigned focusInCount() const
    {
        return m_context->focusInCount;
    }

    unsigned focusOutCount() const
    {
        return m_context->focusOutCount;
    }

    unsigned contentTypeNotificationCount() const
    {
        return m_contentTypeNotificationCount;
    }

    bool isInputMethodEnabled() const
    {
        return m_context->enabled;
    }

    void clearInputMethodCounters()
    {
        m_context->focusInCount = 0;
        m_context->focusOutCount = 0;
        m_context->cursorAreaCount = 0;
        m_context->surroundingCount = 0;
        m_contentTypeNotificationCount = 0;
    }

    void setPreeditCursorOffset(int offset) { m_context->preeditCursorOffset = offset; }
    void setPreeditUnderlineEnd(int end) { m_context->preeditUnderlineEnd = end; }

    void waitForCursorAreaCount(unsigned count, unsigned timeoutMilliseconds = 0)
    {
        if (m_context->cursorAreaCount >= count)
            return;

        m_expectedCursorAreaCount = count;
        m_cursorAreaSourceID = g_idle_add([](gpointer userData) -> gboolean {
            auto* test = static_cast<InputMethodTest*>(userData);
            if (test->m_context->cursorAreaCount >= test->m_expectedCursorAreaCount) {
                test->m_cursorAreaSourceID = 0;
                test->quitMainLoop();
                return FALSE;
            }

            return TRUE;
        }, this);
        runMainLoopWithTimeout(timeoutMilliseconds);
        g_clear_handle_id(&m_cursorAreaSourceID, g_source_remove);
        m_expectedCursorAreaCount = 0;
        g_assert_cmpuint(m_context->cursorAreaCount, >=, count);
    }

    void waitForSurroundingCount(unsigned count, unsigned timeoutMilliseconds = 0)
    {
        if (m_context->surroundingCount >= count)
            return;

        m_expectedSurroundingCount = count;
        m_surroundingSourceID = g_idle_add([](gpointer userData) -> gboolean {
            auto* test = static_cast<InputMethodTest*>(userData);
            if (test->m_context->surroundingCount >= test->m_expectedSurroundingCount) {
                test->m_surroundingSourceID = 0;
                test->quitMainLoop();
                return FALSE;
            }

            return TRUE;
        }, this);
        runMainLoopWithTimeout(timeoutMilliseconds);
        g_clear_handle_id(&m_surroundingSourceID, g_source_remove);
        m_expectedSurroundingCount = 0;
        g_assert_cmpuint(m_context->surroundingCount, >=, count);
    }

    void waitForContentType(WebKitInputPurpose purpose, unsigned hints, unsigned timeoutMilliseconds = 5000)
    {
        if (this->purpose() == purpose && this->hints() == hints)
            return;

        m_expectedPurpose = purpose;
        m_expectedHints = hints;
        m_contentTypeSourceID = g_idle_add([](gpointer userData) -> gboolean {
            auto* test = static_cast<InputMethodTest*>(userData);
            if (test->purpose() == test->m_expectedPurpose && test->hints() == test->m_expectedHints) {
                test->m_contentTypeSourceID = 0;
                test->quitMainLoop();
                return FALSE;
            }

            return TRUE;
        }, this);
        runMainLoopWithTimeout(timeoutMilliseconds);
        g_clear_handle_id(&m_contentTypeSourceID, g_source_remove);
        g_assert_cmpuint(this->purpose(), ==, purpose);
        g_assert_cmpuint(this->hints(), ==, hints);
    }

    void runMainLoopWithTimeout(unsigned timeoutMilliseconds)
    {
        if (timeoutMilliseconds) {
            m_timeoutSourceID = g_timeout_add(timeoutMilliseconds, [](gpointer userData) -> gboolean {
                auto* test = static_cast<InputMethodTest*>(userData);
                test->m_timeoutSourceID = 0;
                test->quitMainLoop();
                return G_SOURCE_REMOVE;
            }, this);
        }
        g_main_loop_run(m_mainLoop);
        g_clear_handle_id(&m_timeoutSourceID, g_source_remove);
    }

    void waitForSurroundingText(const char* text)
    {
        m_expectedSurroundingText = UTF8CString::unsafeFromUTF8(text);
        g_idle_add([](gpointer userData) -> gboolean {
            auto* test = static_cast<InputMethodTest*>(userData);
            if (UTF8CStringView::unsafeFromUTF8(test->m_context->surroundingText) == test->m_expectedSurroundingText) {
                test->quitMainLoop();
                return FALSE;
            }

            return TRUE;
        }, this);
        g_main_loop_run(m_mainLoop);
        m_expectedSurroundingText = { };
    }

#if PLATFORM(GTK) || ENABLE(2022_GLIB_API)
    // The pixels of the visible part of the view, to compare two renderings of the same page.
    Vector<uint8_t> snapshotPixels()
    {
        webkit_web_view_get_snapshot(m_webView.get(), WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr, [](GObject* webView, GAsyncResult* result, gpointer userData) {
            auto* test = static_cast<InputMethodTest*>(userData);
            GUniqueOutPtr<GError> error;
#if USE(GTK4)
            GRefPtr<GdkTexture> texture = adoptGRef(webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(webView), result, &error.outPtr()));
            g_assert_no_error(error.get());
            auto stride = gdk_texture_get_width(texture.get()) * 4;
            test->m_snapshotPixels.resize(stride * gdk_texture_get_height(texture.get()));
            gdk_texture_download(texture.get(), test->m_snapshotPixels.mutableSpan().data(), stride);
#elif PLATFORM(GTK)
            auto* surface = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(webView), result, &error.outPtr());
            g_assert_no_error(error.get());
            cairo_surface_flush(surface);
            test->m_snapshotPixels.append(unsafeMakeSpan(cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface) * cairo_image_surface_get_height(surface)));
            cairo_surface_destroy(surface);
#else
            GRefPtr<WebKitImage> image = adoptGRef(webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(webView), result, &error.outPtr()));
            g_assert_no_error(error.get());
            test->m_snapshotPixels.append(span(webkit_image_as_bytes(image.get())));
#endif
            test->quitMainLoop();
        }, this);
        g_main_loop_run(m_mainLoop);
        g_assert_false(m_snapshotPixels.isEmpty());
        return std::exchange(m_snapshotPixels, { });
    }

    Vector<uint8_t> m_snapshotPixels;
#endif

    GRefPtr<WebKitInputMethodContextMock> m_context;
    Vector<std::unique_ptr<StateRequest>> m_stateRequests;
    size_t m_nextStateRequest { 0 };
    Vector<Event> m_events;
    unsigned m_eventsExpected { 0 };
    UTF8CString m_expectedSurroundingText;
    unsigned m_contentTypeNotificationCount { 0 };
    unsigned m_expectedCursorAreaCount { 0 };
    unsigned m_cursorAreaSourceID { 0 };
    unsigned m_expectedSurroundingCount { 0 };
    unsigned m_surroundingSourceID { 0 };
    unsigned m_timeoutSourceID { 0 };
    WebKitInputPurpose m_expectedPurpose { WEBKIT_INPUT_PURPOSE_FREE_FORM };
    unsigned m_expectedHints { 0 };
    unsigned m_contentTypeSourceID { 0 };
};

static void testWebKitInputMethodContextSimple(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Send a normal character not handled by IM.
    test->keyStrokeAndWaitForEvents(KEY(a), 3);
    g_assert_cmpuint(test->m_events.size(), ==, 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 65);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "a");
    g_assert_false(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::KeyPress);
    g_assert_cmpuint(test->m_events[1].keyCode, ==, 97);
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 65);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "a");
    g_assert_false(test->m_events[2].isComposing);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "a");
    }
    test->resetEditable();

    // Send a normal character handled by IM.
    test->keyStrokeHandledByInputMethodAndWaitForEvents(KEY(a), 3);
    g_assert_cmpuint(test->m_events.size(), ==, 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 65);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "a");
    g_assert_false(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::KeyPress);
    g_assert_cmpuint(test->m_events[1].keyCode, ==, 97);
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 65);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "a");
    g_assert_false(test->m_events[2].isComposing);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "a");
    }
    test->resetEditable();
}

static void testWebKitInputMethodContextSequence(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Compose w + gtk + Enter.
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_false(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionStart);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[2].data, ==, "w");
    g_assert_true(test->m_events[3].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[3].keyCode, ==, 87);
    ASSERT_CMP_CSTRING(test->m_events[3].key, ==, "w");
    g_assert_true(test->m_events[3].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(g), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "wg");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 71);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "g");
    g_assert_true(test->m_events[2].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(t), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "wgt");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 84);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "t");
    g_assert_true(test->m_events[2].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(k), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "wgtk");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 75);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "k");
    g_assert_true(test->m_events[2].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(ISO_Enter), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionEnd);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "WebKitGTK");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 13);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "Enter");
    g_assert_false(test->m_events[2].isComposing);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "WebKitGTK");
    }
    test->resetEditable();

    // Compose w + wpe + Space.
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_false(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionStart);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[2].data, ==, "w");
    g_assert_true(test->m_events[3].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[3].keyCode, ==, 87);
    ASSERT_CMP_CSTRING(test->m_events[3].key, ==, "w");
    g_assert_true(test->m_events[3].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(w), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "ww");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 87);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "w");
    g_assert_true(test->m_events[2].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(p), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "wwp");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 80);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "p");
    g_assert_true(test->m_events[2].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(e), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "wwpe");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 69);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "e");
    g_assert_true(test->m_events[2].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(space), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionEnd);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "WPEWebKit");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 32);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, " ");
    g_assert_false(test->m_events[2].isComposing);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "WPEWebKit");
    }
    test->resetEditable();
}

static void testWebKitInputMethodContextInvalidSequence(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Compose w + w + Space -> invalid sequence.
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_false(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionStart);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[2].data, ==, "w");
    g_assert_true(test->m_events[3].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[3].keyCode, ==, 87);
    ASSERT_CMP_CSTRING(test->m_events[3].key, ==, "w");
    g_assert_true(test->m_events[3].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(w), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "ww");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 87);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "w");
    g_assert_true(test->m_events[2].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(space), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionEnd);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "w");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 32);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, " ");
    g_assert_false(test->m_events[2].isComposing);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "w");
    }
    test->resetEditable();
}

static void testWebKitInputMethodContextCancelSequence(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Compose w + w + Escape -> cancel sequence.
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_false(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionStart);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[2].data, ==, "w");
    g_assert_true(test->m_events[3].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[3].keyCode, ==, 87);
    ASSERT_CMP_CSTRING(test->m_events[3].key, ==, "w");
    g_assert_true(test->m_events[3].isComposing);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(Escape), 3);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_true(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionEnd);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[2].keyCode, ==, 27);
    ASSERT_CMP_CSTRING(test->m_events[2].key, ==, "Escape");
    g_assert_false(test->m_events[2].isComposing);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "");
    }
    test->resetEditable();
}

static void testWebKitInputMethodContextSurrounding(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    g_assert_null(test->surroundingText());
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());

    test->keyStrokeAndWaitForEvents(KEY(a), 3);
    test->keyStrokeAndWaitForEvents(KEY(b), 6);
    test->keyStrokeAndWaitForEvents(KEY(c), 9);
    g_assert_cmpstr(test->surroundingText(), ==, "abc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 3);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();

    // Check preedit string is not included in surrounding.
    // 1. Preedit string at the beginning of context.
    test->keyStrokeAndWaitForEvents(KEY(Left), 2);
    test->keyStrokeAndWaitForEvents(KEY(Left), 4);
    test->keyStrokeAndWaitForEvents(KEY(Left), 6);
    g_assert_cmpstr(test->surroundingText(), ==, "abc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_cmpstr(test->surroundingText(), ==, "abc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->keyStrokeAndWaitForEvents(KEY(g), 7);
    test->keyStrokeAndWaitForEvents(KEY(t), 10);
    test->keyStrokeAndWaitForEvents(KEY(k), 13);
    g_assert_cmpstr(test->surroundingText(), ==, "abc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->keyStrokeAndWaitForEvents(KEY(ISO_Enter), 16);
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKabc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 9);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();
    // 2. Preedit string in the middle of context.
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKabc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 9);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->keyStrokeAndWaitForEvents(KEY(w), 7);
    test->keyStrokeAndWaitForEvents(KEY(p), 10);
    test->keyStrokeAndWaitForEvents(KEY(e), 13);
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKabc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 9);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->keyStrokeAndWaitForEvents(KEY(space), 16);
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 18);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();
    // 3. Preedit string at the end of context.
    test->keyStrokeAndWaitForEvents(KEY(Right), 2);
    test->keyStrokeAndWaitForEvents(KEY(Right), 4);
    test->keyStrokeAndWaitForEvents(KEY(Right), 6);
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 21);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 21);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->keyStrokeAndWaitForEvents(KEY(g), 7);
    test->keyStrokeAndWaitForEvents(KEY(t), 10);
    test->keyStrokeAndWaitForEvents(KEY(k), 13);
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 21);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->keyStrokeAndWaitForEvents(KEY(ISO_Enter), 16);
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabcWebKitGTK");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 30);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();

    // Check selection cursor.
    test->keyStrokeAndWaitForEvents(KEY(Left), 2, { WebViewTest::Modifiers::Shift });
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabcWebKitGTK");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 29);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 30);
    test->keyStrokeAndWaitForEvents(KEY(Home), 4, { WebViewTest::Modifiers::Shift });
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 30);
    test->keyStrokeAndWaitForEvents(KEY(Left), 6);
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(Right), 2, { WebViewTest::Modifiers::Shift });
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabcWebKitGTK");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 1);
    test->keyStrokeAndWaitForEvents(KEY(End), 4, { WebViewTest::Modifiers::Shift });
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 30);
    test->keyStrokeAndWaitForEvents(KEY(Right), 6);
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabcWebKitGTK");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 30);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();

    // Check text replacements (get surrounding + delete surrounding).
    test->keyStrokeAndWaitForEvents(KEY(colon), 3);
    test->keyStrokeAndWaitForEvents(KEY(minus), 6);
    test->keyStrokeAndWaitForEvents(KEY(parenright), 9);
    test->waitForSurroundingText("WebKitGTKWPEWebKitabcWebKitGTK😀️");
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabcWebKitGTK😀️");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 37);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();

    // Check multiline context.
    test->keyStrokeAndWaitForEvents(KEY(Return), 3);
    test->keyStrokeAndWaitForEvents(KEY(a), 6);
    test->waitForSurroundingText("WebKitGTKWPEWebKitabcWebKitGTK😀️\na");
    g_assert_cmpstr(test->surroundingText(), ==, "WebKitGTKWPEWebKitabcWebKitGTK😀️\na");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 39);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, test->surroundingCursorIndex());
    test->m_events.clear();
}

static void testWebKitInputMethodContextSurroundingLongText(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    auto repeated = [](const char* string, unsigned count) {
        GString* result = g_string_new(nullptr);
        for (unsigned i = 0; i < count; ++i)
            g_string_append(result, string);
        return GUniquePtr<char>(g_string_free(result, FALSE));
    };
    // A selection change made by a script is sent to the input method with the next rendering update, which
    // the test doesn't wait for, so the selection is set next to its final position and completed with a key press.
    // The surrounding text of that intermediate selection differs from the expected one.
    auto setValueAndSelection = [&](const char* value, unsigned start, unsigned end, const char* expectedSurroundingText) {
        unsigned scriptStart = start;
        unsigned scriptEnd = end;
        unsigned key = KEY(Right);
        OptionSet<WebViewTest::Modifiers> modifiers;
        if (start < end) {
            scriptEnd--;
            modifiers.add(WebViewTest::Modifiers::Shift);
        } else if (start)
            scriptStart = scriptEnd = start - 1;
        else {
            scriptStart = scriptEnd = 1;
            key = KEY(Left);
        }
        GUniquePtr<char> script(g_strdup_printf("input.value = %s; input.setSelectionRange(%u, %u)", value, scriptStart, scriptEnd));
        test->runJavaScriptAndWaitUntilFinished(script.get(), nullptr);
        test->keyStrokeAndWaitForEvents(key, 2, modifiers);
        test->m_events.clear();
        test->waitForSurroundingText(expectedSurroundingText);
    };

    // Only the 1000 characters before and after the selection are sent.
    {
        GUniquePtr<char> expected(g_strconcat(repeated("a", 1000).get(), repeated("b", 1000).get(), nullptr));
        setValueAndSelection("'a'.repeat(1500) + 'b'.repeat(1500)", 1500, 1500, expected.get());
        g_assert_cmpuint(test->surroundingCursorIndex(), ==, 1000);
        g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 1000);
    }

    // Near the start of the field, all the text before the caret is sent.
    setValueAndSelection("'a'.repeat(3000)", 10, 10, repeated("a", 1010).get());
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 10);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 10);

    // The selected text is always sent whole.
    setValueAndSelection("'a'.repeat(5000)", 1500, 3000, repeated("a", 3500).get());
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 1000);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 2500);

    // The offset of delete-surrounding is still relative to the caret.
    {
        GUniquePtr<char> expected(g_strconcat(repeated("a", 1000).get(), repeated("b", 1000).get(), nullptr));
        setValueAndSelection("'a'.repeat(1500) + 'b'.repeat(1500)", 1500, 1500, expected.get());
    }
    test->deleteSurrounding(-1, 2);
    test->assertJavaScriptBecomesTrue("input.value === 'a'.repeat(1499) + 'b'.repeat(1499)");

    // The preedit string is not sent and the limits apply on both sides of it. The cursor area is sent
    // right before the surrounding text, so once it changes, the surrounding text is up to date too.
    {
        GUniquePtr<char> expected(g_strconcat(repeated("a", 1000).get(), repeated("c", 1000).get(), nullptr));
        setValueAndSelection("'a'.repeat(1500) + 'c'.repeat(1500)", 1500, 1500, expected.get());
        test->clearInputMethodCounters();
        test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
        test->keyStrokeAndWaitForEvents(KEY(w), 7);
        test->waitForCursorAreaCount(2, 1000);
        g_assert_cmpstr(test->surroundingText(), ==, expected.get());
        g_assert_cmpuint(test->surroundingCursorIndex(), ==, 1000);
        test->keyStrokeAndWaitForEvents(KEY(Escape), 10);
        test->m_events.clear();
    }

    // A surrogate pair split by the limits is left out. The emoji is 2 UTF-16 code units and 4 UTF-8 bytes.
    {
        GUniquePtr<char> expected(g_strconcat(repeated("😀", 499).get(), "b", nullptr));
        setValueAndSelection("'😀'.repeat(600) + 'b'", 1201, 1201, expected.get());
        g_assert_cmpuint(test->surroundingCursorIndex(), ==, 499 * 4 + 1);
    }
    {
        GUniquePtr<char> expected(g_strconcat("b", repeated("😀", 499).get(), nullptr));
        setValueAndSelection("'b' + '😀'.repeat(600)", 0, 0, expected.get());
        g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    }

    // An unpaired surrogate at the ends of the field is not split by the limits, so it is kept. It is sent as U+FFFD.
    setValueAndSelection("'\\uDC00a'", 0, 0, "\xEF\xBF\xBD" "a");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 0);
    setValueAndSelection("'a\\uD800'", 2, 2, "a" "\xEF\xBF\xBD");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 4);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 4);
}

static void testWebKitInputMethodContextSurroundingLongTextEditableStart(InputMethodTest* test, gconstpointer)
{
    // The editable content starts with an element, not with text, and the page has more than
    // 1000 characters before it. None of the page text is sent.
    test->loadHtml("<html><body><p id='page'></p><div id='editable' contenteditable><p><br></p><p>xyz</p></div>"
        "<script>page.textContent = 'a'.repeat(1500)</script></body></html>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->waitForSurroundingCount(1, 5000);
    g_assert_cmpstr(test->surroundingText(), ==, "\nxyz");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 0);
}

static void testWebKitInputMethodContextSurroundingLongTextUncountedContent(InputMethodTest* test, gconstpointer)
{
    // Images count as one character each when the limit is applied before the selection, but they are not
    // part of the surrounding text. An unpaired surrogate after the caret is kept, and the caret stays at 0.
    test->loadHtml("<html><body><div id='editable' contenteditable><p id='paragraph'>x<span id='tail'></span></p></div><script>"
        "tail.textContent = '\\uDC00b';"
        "for (let i = 0; i < 1100; ++i) paragraph.insertBefore(document.createElement('img'), tail);"
        "</script></body></html>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->waitForSurroundingCount(1, 5000);
    test->clearInputMethodCounters();

    test->runJavaScriptAndWaitUntilFinished("getSelection().collapse(tail.firstChild, 0)", nullptr);
    test->waitForSurroundingCount(1, 5000);
    g_assert_cmpstr(test->surroundingText(), ==, "\xEF\xBF\xBD" "b");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 0);

    // An unpaired surrogate right after the start of the surrounding text is kept too.
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("getSelection().collapse(tail.firstChild, 2)", nullptr);
    test->waitForSurroundingCount(1, 5000);
    g_assert_cmpstr(test->surroundingText(), ==, "\xEF\xBF\xBD" "b");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 4);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 4);

    // An unpaired surrogate is kept when the limit falls right after it, before content that is not counted.
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("editable.replaceChildren('a'.repeat(999) + '\\uD800', document.createElement('img'));"
        "getSelection().collapse(editable.firstChild, 0)", nullptr);
    test->waitForSurroundingCount(1, 5000);
    GUniquePtr<char> text(g_strnfill(999, 'a'));
    GUniquePtr<char> expected(g_strconcat(text.get(), "\xEF\xBF\xBD", nullptr));
    g_assert_cmpstr(test->surroundingText(), ==, expected.get());
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 0);
    g_assert_cmpuint(test->surroundingSelectionIndex(), ==, 0);
}

static void testWebKitInputMethodContextDeleteSurroundingContentEditable(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><h1>Title</h1><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'abc'; getSelection().collapse(editable.firstChild, 3)", nullptr);

    test->deleteSurrounding(-1, 1);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "ab");
}

static void testWebKitInputMethodContextDeleteSurroundingBeforeStart(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><h1>Title</h1><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'abc'; getSelection().collapse(editable.firstChild, 1)", nullptr);

    test->deleteSurrounding(-2, 2);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "abc");
    auto* jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().focusNode === editable.firstChild && getSelection().focusOffset === 1", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));
}

static void testWebKitInputMethodContextDeleteSurroundingUTF16(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // The emoji is 2 UTF-16 code units.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'a😀b'; getSelection().collapse(editable.firstChild, 3)", nullptr);
    test->deleteSurrounding(-2, 2);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "ab");

    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'a😀b'; getSelection().collapse(editable.firstChild, 1)", nullptr);
    test->deleteSurrounding(0, 3);
    textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "a");
}

static void testWebKitInputMethodContextDeleteSurroundingSelection(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // The offset is counted from the start of the selection, and the deleted text can include part of the selection.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'abcd'; getSelection().setBaseAndExtent(editable.firstChild, 1, editable.firstChild, 3)", nullptr);
    test->deleteSurrounding(-1, 2);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "cd");
}

static void testWebKitInputMethodContextDeleteSurroundingMoveCursor(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Deleting 0 code units moves the cursor by the offset.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'a😀b'; getSelection().collapse(editable.firstChild, 4)", nullptr);
    test->deleteSurrounding(-3, 0);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "a😀b");
    auto* jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusNode === editable.firstChild && getSelection().focusOffset === 1", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));
}

static void testWebKitInputMethodContextDeleteSurroundingSurrogatePair(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // A range that splits a surrogate pair is extended to the whole pair.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'a😀b'; getSelection().collapse(editable.firstChild, 4)", nullptr);
    test->deleteSurrounding(-2, 2);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "a");
    auto* jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusOffset === 1", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));

    // A caret move never ends between the two halves of a surrogate pair.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'a😀b'; getSelection().collapse(editable.firstChild, 4)", nullptr);
    test->deleteSurrounding(-2, 0);
    textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "a😀b");
    jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusOffset === 3", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));
}

static void testWebKitInputMethodContextDeleteSurroundingSurrogatePairPassword(InputMethodTest* test, gconstpointer)
{
    // Password fields allow a caret between the two halves of a surrogate pair, so a split range is not adjusted by the editing code.
    test->loadHtml("<html><body><input id='editable' type='password'></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    test->runJavaScriptAndWaitUntilFinished("editable.value = 'a😀'; editable.setSelectionRange(3, 3)", nullptr);
    test->deleteSurrounding(-1, 1);
    // Compare in JavaScript, since an unpaired surrogate would be lost in the conversion to UTF-8.
    auto* jsResult = test->runJavaScriptAndWaitUntilFinished("editable.value === 'a'", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));

    test->runJavaScriptAndWaitUntilFinished("editable.value = 'a😀b'; editable.setSelectionRange(4, 4)", nullptr);
    test->deleteSurrounding(-2, 0);
    jsResult = test->runJavaScriptAndWaitUntilFinished("editable.selectionStart === 3 && editable.selectionEnd === 3", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));
}

static void testWebKitInputMethodContextDeleteSurroundingGraphemeCluster(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // An input method can delete a part of a grapheme cluster, like a combining mark.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'e\\u0301'; getSelection().collapse(editable.firstChild, 2)", nullptr);
    test->deleteSurrounding(-1, 1);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "e");
    auto* jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusOffset === 1", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));

    // A Thai tone mark.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = '\\u0E01\\u0E48'; getSelection().collapse(editable.firstChild, 2)", nullptr);
    test->deleteSurrounding(-1, 1);
    textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "\u0E01");
    jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusOffset === 1", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));

    // A range that starts inside a grapheme cluster.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = 'e\\u0301x'; getSelection().collapse(editable.firstChild, 3)", nullptr);
    test->deleteSurrounding(-2, 2);
    textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "e");
    jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusOffset === 1", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));

    // The last emoji of a ZWJ sequence.
    test->runJavaScriptAndWaitUntilFinished("editable.textContent = '👨\\u200D👦'; getSelection().collapse(editable.firstChild, 5)", nullptr);
    test->deleteSurrounding(-2, 2);
    textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "👨\u200D");
    jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusOffset === 3", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));
}

static void testWebKitInputMethodContextDeleteSurroundingPrevented(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<html><body><div id='editable' contenteditable></div></body></html>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // When nothing is deleted, the range is not left selected and the caret moves to its start.
    test->runJavaScriptAndWaitUntilFinished("editable.addEventListener('beforeinput', event => event.preventDefault()); editable.textContent = 'abc'; getSelection().collapse(editable.firstChild, 3)", nullptr);
    test->deleteSurrounding(-2, 1);
    auto textContent = test->editableTextContent();
    g_assert_cmpstr(textContent.get(), ==, "abc");
    auto* jsResult = test->runJavaScriptAndWaitUntilFinished("getSelection().isCollapsed && getSelection().focusOffset === 1", nullptr);
    g_assert_true(WebViewTest::javascriptResultToBoolean(jsResult));
}

static void testWebKitInputMethodContextReset(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Compose w + w + click -> reset sequence.
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    ASSERT_CMP_CSTRING(test->m_events[0].key, ==, "Unidentified");
    g_assert_false(test->m_events[0].isComposing);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionStart);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "");
    g_assert_true(test->m_events[2].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[2].data, ==, "w");
    g_assert_true(test->m_events[3].type == InputMethodTest::Event::Type::KeyUp);
    g_assert_cmpuint(test->m_events[3].keyCode, ==, 87);
    ASSERT_CMP_CSTRING(test->m_events[3].key, ==, "w");
    g_assert_true(test->m_events[3].isComposing);
    test->m_events.clear();
    test->clickAndWaitForEvents(1);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::CompositionEnd);
    ASSERT_CMP_CSTRING(test->m_events[0].data, ==, "w");
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "w");
    }
    test->resetEditable();
}

// Two fields whose InputMethodState compares equal, the case WebPage::setInputMethodState
// short-circuits.
static const char* twoFieldsHTML = "<html><body>"
    "<input id='editable' type='text' value='one' spellcheck='false'>"
    "<input id='second' type='text' value='two' spellcheck='false'>"
    "</body></html>";

// The same two fields, both empty, so that the surrounding text does not change either.
static const char* twoEmptyFieldsHTML = "<html><body>"
    "<input id='editable' type='text' spellcheck='false'>"
    "<input id='second' type='text' spellcheck='false'>"
    "</body></html>";

static void testWebKitInputMethodContextCursorArea(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    // Use a font small enough that one character moves the caret by less than 10 pixels.
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('editable').style.font = '8px monospace'", nullptr);
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->waitForCursorAreaCount(1, 1000);
    auto previousArea = test->cursorArea();
    g_assert_cmpint(previousArea.width, >, 0);
    g_assert_cmpint(previousArea.height, >, 0);

    // Every caret move must be reported, however small.
    for (unsigned key : { KEY(a), KEY(b), KEY(c) }) {
        auto areaCountBeforeTyping = test->cursorAreaCount();
        test->keyStrokeAndWaitForEvents(key, 3);
        test->m_events.clear();
        test->waitForCursorAreaCount(areaCountBeforeTyping + 1, 1000);
        auto area = test->cursorArea();
        g_assert_cmpint(area.x, >, previousArea.x);
        g_assert_cmpint(area.x - previousArea.x, <, 10);
        previousArea = area;
    }

    // Focusing the same field again must send the cursor area and the surrounding text again,
    // although neither has changed.
    test->unfocusEditableAndWaitUntilInputMethodDisabled();
    test->clearInputMethodCounters();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->waitForCursorAreaCount(1, 1000);
    test->waitForSurroundingCount(1, 1000);
}

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
static void testWebKitInputMethodContextTapEndsComposition(InputMethodTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip("Needs the WPE platform API");
        return;
    }

    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->runJavaScriptAndWaitUntilFinished("window.compositionEnded = false; editable.addEventListener('compositionend', () => { window.compositionEnded = true; })", nullptr);

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(g), 3);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(t), 3);
    test->m_events.clear();
    g_assert_false(WebViewTest::javascriptResultToBoolean(test->runJavaScriptAndWaitUntilFinished("window.compositionEnded", nullptr)));

    // A tap at the start of the field ends the composition, keeping its text, and then moves the caret,
    // as a click does. Otherwise the input method keeps editing the composition the caret has left.
    test->tapTouchscreen(10, 12);
    test->assertJavaScriptBecomesTrue("window.compositionEnded && editable.selectionStart === 0");
    auto editableValue = test->editableValue();
    g_assert_cmpstr(editableValue.get(), ==, "wgt");
}
#endif

static void testWebKitInputMethodContextPreeditCursor(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Report the input method caret inside the preedit rather than at its end.
    test->setPreeditCursorOffset(1);

    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(g), 3);
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(t), 3);
    test->m_events.clear();

    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "wgt");
    }

    // The composition starts where the input method said its caret was, one code unit in. With the
    // caret left at the end of the preedit this would be 3.
    g_assert_cmpuint(test->editableSelectionStart(), ==, 1);
    g_assert_cmpuint(test->editableSelectionEnd(), ==, 1);

    test->keyStrokeAndWaitForEvents(KEY(Escape), 3);
}

static void testWebKitInputMethodContextPreeditCursorMove(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();

    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    test->keyStrokeAndWaitForEvents(KEY(g), 7);
    test->keyStrokeAndWaitForEvents(KEY(t), 10);
    test->m_events.clear();
    g_assert_cmpuint(test->editableSelectionStart(), ==, 3);
    test->runJavaScriptAndWaitUntilFinished("window.inputTypes = []; input.addEventListener('beforeinput', event => inputTypes.push(event.inputType))", nullptr);

    // The input method moves its caret inside the preedit without changing the text.
    test->setPreeditCursorOffset(1);
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "wgt");
    }
    g_assert_cmpuint(test->editableSelectionStart(), ==, 1);
    g_assert_cmpuint(test->editableSelectionEnd(), ==, 1);
    g_assert_cmpuint(test->m_events.size(), ==, 2);
    g_assert_true(test->m_events[0].type == InputMethodTest::Event::Type::KeyDown);
    g_assert_cmpuint(test->m_events[0].keyCode, ==, 229);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "wgt");
    test->m_events.clear();
    {
        auto* jsResult = test->runJavaScriptAndWaitUntilFinished("JSON.stringify(inputTypes)", nullptr);
        GUniquePtr<char> inputTypes(WebViewTest::javascriptResultToCString(jsResult));
        g_assert_cmpstr(inputTypes.get(), ==, "[\"insertCompositionText\"]");
    }

    // And back to the end.
    test->setPreeditCursorOffset(3);
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    g_assert_cmpuint(test->editableSelectionStart(), ==, 3);
    g_assert_cmpuint(test->editableSelectionEnd(), ==, 3);
    test->m_events.clear();

    // An update with nothing changed is still ignored.
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    g_assert_cmpuint(test->editableSelectionStart(), ==, 3);
    g_assert_true(test->m_events.isEmpty());

    // An update that only changes the underlines, as when a Japanese input method moves to another clause.
    test->setPreeditUnderlineEnd(1);
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    g_assert_cmpuint(test->editableSelectionStart(), ==, 3);
    g_assert_cmpuint(test->m_events.size(), ==, 2);
    g_assert_true(test->m_events[1].type == InputMethodTest::Event::Type::CompositionUpdate);
    ASSERT_CMP_CSTRING(test->m_events[1].data, ==, "wgt");
    test->m_events.clear();

    test->keyStrokeAndWaitForEvents(KEY(Escape), 3);
}

static void testWebKitInputMethodContextPreeditCursorAstral(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // The input method puts its caret two code points in, after both emoji. Each emoji is two UTF-16 code units long.
    test->setPreeditCursorOffset(2);
    test->m_context->preedit = g_string_new("\xF0\x9F\x98\x80\xF0\x9F\x98\x80" "a");
    g_signal_emit_by_name(test->m_context.get(), "preedit-started", nullptr);
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    test->assertJavaScriptBecomesTrue("editable.value === '\\uD83D\\uDE00\\uD83D\\uDE00a'");

    // Counted in UTF-16 code units this would be 2, between the two emoji.
    g_assert_cmpuint(test->editableSelectionStart(), ==, 4);
    g_assert_cmpuint(test->editableSelectionEnd(), ==, 4);
}

static void testWebKitInputMethodContextDeleteSurroundingAfterQueuedCommits(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("window.insertions = 0; input.addEventListener('input', event => { if (event.inputType === 'insertText') insertions++; });", nullptr);

    // Telex: "a" typed twice becomes "â". The input method commits "a", then replaces it: it deletes it and commits "â".
    // Commits are key events, so while the commit of "x" is being handled, the other commits wait in the key event
    // queue. The deletion must wait behind them too, or it deletes "x" instead of "a".
    g_signal_emit_by_name(test->m_context.get(), "committed", "x", nullptr);
    g_signal_emit_by_name(test->m_context.get(), "committed", "a", nullptr);
    test->deleteSurrounding(-1, 1);
    g_signal_emit_by_name(test->m_context.get(), "committed", "\xc3\xa2", nullptr);
    test->assertJavaScriptBecomesTrue("insertions === 3");
    auto editableValue = test->editableValue();
    g_assert_cmpstr(editableValue.get(), ==, "x\xc3\xa2");
}

static void testWebKitInputMethodContextCancelKeepsQueuedCommits(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // While the commit of "x" is being handled, the commit of "y" and the preedit "z" wait in the key event queue.
    // A click ends the composition, after both of them.
    g_signal_emit_by_name(test->m_context.get(), "committed", "x", nullptr);
    g_signal_emit_by_name(test->m_context.get(), "committed", "y", nullptr);
    test->m_context->preedit = g_string_new("z");
    g_signal_emit_by_name(test->m_context.get(), "preedit-started", nullptr);
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    // Click past the end of the text, so the caret stays at the end.
    test->clickMouseButton(150, 30);
    test->assertJavaScriptBecomesTrue("input.value.length >= 3");
    auto editableValue = test->editableValue();
    g_assert_cmpstr(editableValue.get(), ==, "xyz");
}

static void testWebKitInputMethodContextDeleteSurroundingDuringComposition(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    // "Im " was already typed, and the input method composes "fine" after it (e.g. predictive text).
    test->runJavaScriptAndWaitUntilFinished("editable.value = 'Im '; editable.setSelectionRange(3, 3);"
        "window.compositionEvents = []; editable.addEventListener('compositionstart', () => compositionEvents.push('start'));"
        "editable.addEventListener('compositionend', () => compositionEvents.push('end'));", nullptr);
    test->m_context->preedit = g_string_new("fine");
    g_signal_emit_by_name(test->m_context.get(), "preedit-started", nullptr);
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    test->assertJavaScriptBecomesTrue("editable.value === 'Im fine' && compositionEvents.join() === 'start'");

    // An autocorrection of the previous word: the surrounding text the input method sees is "Im ", so it deletes it.
    // The preedit is removed first, as text-input-v3 orders it.
    test->deleteSurrounding(-3, 3);
    test->assertJavaScriptBecomesTrue("editable.value === '' && compositionEvents.join() === 'start,end'");

    // Then it commits the corrected word and sends the preedit again.
    g_signal_emit_by_name(test->m_context.get(), "committed", "I'm ", nullptr);
    g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
    test->assertJavaScriptBecomesTrue("editable.value === \"I'm fine\" && compositionEvents.join() === 'start,end,start'");
}

static void testWebKitInputMethodContextPreeditOverSelection(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("window.inputTypes = []; input.addEventListener('beforeinput', event => inputTypes.push(event.inputType)); input.value = 'Hello world'; input.setSelectionRange(6, 11)", nullptr);

    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    test->m_events.clear();
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "Hello w");
        auto* jsResult = test->runJavaScriptAndWaitUntilFinished("JSON.stringify(inputTypes)", nullptr);
        GUniquePtr<char> inputTypes(WebViewTest::javascriptResultToCString(jsResult));
        g_assert_cmpstr(inputTypes.get(), ==, "[\"insertCompositionText\"]");
    }

    test->keyStrokeAndWaitForEvents(KEY(Escape), 3);
    test->m_events.clear();
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "Hello ");
        auto* jsResult = test->runJavaScriptAndWaitUntilFinished("JSON.stringify(inputTypes)", nullptr);
        GUniquePtr<char> inputTypes(WebViewTest::javascriptResultToCString(jsResult));
        g_assert_cmpstr(inputTypes.get(), ==, "[\"insertCompositionText\",\"deleteCompositionText\"]");
    }
}

static void testWebKitInputMethodContextCommitWithoutPreedit(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("window.inputEvents = [];"
        "for (let type of ['compositionstart', 'compositionupdate', 'compositionend'])"
        "    input.addEventListener(type, event => inputEvents.push(event.type));"
        "input.addEventListener('beforeinput', event => inputEvents.push(event.type + ':' + event.inputType));", nullptr);

    // An input method can commit text that was never shown as a preedit, for example a whole word suggestion.
    // No composition is in progress, so the text is inserted as typing, without any composition events.
    g_signal_emit_by_name(test->m_context.get(), "committed", "hello", nullptr);
    {
        auto editableValue = test->editableValue();
        g_assert_cmpstr(editableValue.get(), ==, "hello");
        auto* jsResult = test->runJavaScriptAndWaitUntilFinished("JSON.stringify(inputEvents)", nullptr);
        GUniquePtr<char> inputEvents(WebViewTest::javascriptResultToCString(jsResult));
        g_assert_cmpstr(inputEvents.get(), ==, "[\"beforeinput:insertText\"]");
    }
}

#if PLATFORM(GTK) || ENABLE(2022_GLIB_API)
// A contenteditable, because an <input> clips the bottom row of its line, where the preedit underline is painted.
// The caret is set inside the text, so that an underline running past the end of the preedit is painted under it.
static const char* preeditUnderlinesHTML = "<html><body>"
    "<div id='editable' contenteditable spellcheck='false' style='font: 40px monospace; caret-color: transparent'"
    " onkeydown='logKeyDown()' onkeyup='logKeyUp()' onkeypress='logKeyPress()'>abcdefgh</div><script>"
    "editable.addEventListener('compositionstart', logCompositionEvent);"
    "editable.addEventListener('compositionupdate', logCompositionEvent);"
    "editable.addEventListener('compositionend', logCompositionEvent);"
    "function logCompositionEvent(event) { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : event.type, 'data' : event.data }) }"
    "function logKeyDown() { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : 'keyDown', 'keyCode' : event.keyCode, 'key' : event.key, 'isComposing' : event.isComposing }) }"
    "function logKeyUp() { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : 'keyUp', 'keyCode' : event.keyCode, 'key' : event.key, 'isComposing' : event.isComposing }) }"
    "function logKeyPress() { window.webkit.messageHandlers.imEvent.postMessage({ 'type' : 'keyPress', 'keyCode' : event.keyCode }) }"
    "</script></body></html>";

static void testWebKitInputMethodContextPreeditUnderlines(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(preeditUnderlinesHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("getSelection().collapse(editable.firstChild, 4)", nullptr);

    // Make the preedit longer, "wxyz", then shorter, "wx".
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    test->m_events.clear();
    for (auto keyval : { KEY(x), KEY(y), KEY(z), KEY(BackSpace), KEY(BackSpace) }) {
        test->keyStrokeAndWaitForEvents(keyval, 3);
        test->m_events.clear();
    }
    {
        auto textContent = test->editableTextContent();
        g_assert_cmpstr(textContent.get(), ==, "abcdwxefgh");
    }
    auto shortenedPreeditPixels = test->snapshotPixels();

    test->keyStrokeAndWaitForEvents(KEY(Escape), 3);
    test->m_events.clear();
    {
        auto textContent = test->editableTextContent();
        g_assert_cmpstr(textContent.get(), ==, "abcdefgh");
    }
    test->runJavaScriptAndWaitUntilFinished("getSelection().collapse(editable.firstChild, 4)", nullptr);

    // The same preedit, "wx", typed directly.
    test->keyStrokeAndWaitForEvents(KEY(w), 4, { WebViewTest::Modifiers::Control, WebViewTest::Modifiers::Shift });
    test->m_events.clear();
    test->keyStrokeAndWaitForEvents(KEY(x), 3);
    test->m_events.clear();
    {
        auto textContent = test->editableTextContent();
        g_assert_cmpstr(textContent.get(), ==, "abcdwxefgh");
    }
    auto typedPreeditPixels = test->snapshotPixels();

    // No underline of the longer preedit may be left under "ef".
    g_assert_true(shortenedPreeditPixels == typedPreeditPixels);

    test->keyStrokeAndWaitForEvents(KEY(Escape), 3);
}
#endif

static void testWebKitInputMethodContextFocusChange(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(twoFieldsHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->waitForSurroundingText("one");
    g_assert_cmpstr(test->surroundingText(), ==, "one");

    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('second').focus()", nullptr);
    test->waitForSurroundingText("two");

    // The keyboard must stay open across the move: no focus out/in cycle, no content type change.
    g_assert_cmpuint(test->focusOutCount(), ==, 0);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->contentTypeNotificationCount(), ==, 0);

    // Here the new surrounding text is the only hint the embedder gets that anything happened.
    g_assert_cmpstr(test->surroundingText(), ==, "two");

    // Repeat the move between two empty fields, where the surrounding text does not change either.
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('second').blur()", nullptr);
    test->waitUntilInputMethodDisabled();
    test->loadHtml(twoEmptyFieldsHTML, nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('second').focus()", nullptr);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'second'");

    g_assert_cmpuint(test->focusOutCount(), ==, 0);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->contentTypeNotificationCount(), ==, 0);

    // surroundingCount() stays 0: nothing at all reaches the embedder.
    // This is a gap, not intentional behaviour.
}

static void testWebKitInputMethodContextFocusBlurRefocus(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(twoFieldsHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->waitForSurroundingText("one");

    // Calling blur() and then focus() on the field in the same task is not a focus change for the embedder.
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("editable.blur(); editable.focus()", nullptr);
    test->waitForPendingInputMethodResetAfterBlur();
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_cmpuint(test->focusOutCount(), ==, 0);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->contentTypeNotificationCount(), ==, 0);
    g_assert_true(test->isInputMethodEnabled());

    // blur() alone still makes the input method context get a focus out.
    test->clearInputMethodCounters();
    test->unfocusEditableAndWaitUntilInputMethodDisabled();
    g_assert_cmpuint(test->focusOutCount(), ==, 1);
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->focusInCount(), ==, 1);

    // Calling blur() on the field and then focus() on another field in the same task is like moving
    // the focus directly, see focus-change: no focus out/in cycle, only the new surrounding text.
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("editable.blur(); second.focus()", nullptr);
    test->waitForSurroundingText("two");
    test->waitForPendingInputMethodResetAfterBlur();
    g_assert_cmpuint(test->focusOutCount(), ==, 0);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->contentTypeNotificationCount(), ==, 0);
    g_assert_true(test->isInputMethodEnabled());
}

static void testWebKitInputMethodContextRemoveFocusedElement(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(twoFieldsHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // Removing the focused field moves the focus to the viewport without a blur event.
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("editable.remove()", nullptr);
    test->waitUntilInputMethodDisabled();
    g_assert_cmpuint(test->focusOutCount(), ==, 1);
}

static void testWebKitInputMethodContextBlurRefocusInteraction(InputMethodTest* test, gconstpointer)
{
    // The button calls blur() and then focus() on the field from its click handler. It does not take the focus.
    test->loadHtml("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>"
        "<input id='editable' style='top:0' spellcheck='false'>"
        "<button style='top:50px' onmousedown='event.preventDefault()' onclick='editable.blur(); editable.focus()'></button>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);

    // Focusing again by a user interaction no longer inhibits the on-screen keyboard. The embedder
    // is told about the change of content type only, not about a new focus.
    test->clearInputMethodCounters();
    test->clickMouseButton(20, 65);
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_FREE_FORM, 0);
    test->waitForPendingInputMethodResetAfterBlur();
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_cmpuint(test->focusOutCount(), ==, 0);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_true(test->isInputMethodEnabled());
}

#if ENABLE(WPE_PLATFORM)
// Hiding the view, as when switching to another tab, takes the focus away from the page. The focused field gets a
// blur event but stays the focused element of its document, and gets a focus event again when the view is shown.
// The second script in each helper makes sure that a state update held back until the next run loop iteration, if
// any, has reached the UI process before the caller checks it.
static void hideViewAndWaitUntilPageUnfocused(InputMethodTest* test)
{
    test->hideView();
    test->assertJavaScriptBecomesTrue("!document.hasFocus()");
    test->runJavaScriptAndWaitUntilFinished("void 0", nullptr);
}

static void showViewAndWaitUntilPageFocused(InputMethodTest* test)
{
    test->showInWindow();
    test->assertJavaScriptBecomesTrue("document.hasFocus()");
    test->runJavaScriptAndWaitUntilFinished("void 0", nullptr);
}

// The view can also lose the focus and stay visible, as when the focus moves to another window or widget.
static void unfocusViewAndWaitUntilPageUnfocused(InputMethodTest* test)
{
    wpe_view_focus_out(webkit_web_view_get_wpe_view(test->webView()));
    test->assertJavaScriptBecomesTrue("!document.hasFocus()");
    test->runJavaScriptAndWaitUntilFinished("void 0", nullptr);
}

static void focusViewAndWaitUntilPageFocused(InputMethodTest* test)
{
    wpe_view_focus_in(webkit_web_view_get_wpe_view(test->webView()));
    test->assertJavaScriptBecomesTrue("document.hasFocus()");
    test->runJavaScriptAndWaitUntilFinished("void 0", nullptr);
}

static bool loadFieldForViewFocusTest(InputMethodTest* test, const char* html = "<input id='editable' style='top:0' spellcheck='false'>"
    "<input id='second' style='top:50px' spellcheck='false'>")
{
    if (!test->m_display) {
        g_test_skip("Needs the WPE platform API");
        return false;
    }

    GUniquePtr<char> page(g_strconcat("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>", html, nullptr));
    test->loadHtml(page.get(), nullptr);
    test->waitUntilLoadFinished();
    return true;
}

static void clickFieldAndWaitUntilInputMethodEnabled(InputMethodTest* test)
{
    test->clickMouseButton(20, 15);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    test->waitUntilInputMethodEnabled();
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_NONE);
}

// The input method forgets the cursor area and the surrounding text when the view loses the focus, and must get both
// again when the view gets the focus back, even though the selection did not change.
static void waitForCursorAreaAndSurroundingText(InputMethodTest* test)
{
    test->waitForCursorAreaCount(1, 1000);
    test->waitForSurroundingCount(1, 1000);
    g_assert_cmpstr(test->surroundingText(), ==, "abc");
    g_assert_cmpuint(test->surroundingCursorIndex(), ==, 3);
}

static void testWebKitInputMethodContextViewFocusOutAndIn(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A field focused by a user interaction gets the input method back, with the cursor area and the surrounding text.
    // The page getting the focus back is not a user interaction, so by default the on-screen keyboard is inhibited
    // until the user taps the field again.
    clickFieldAndWaitUntilInputMethodEnabled(test);
    test->runJavaScriptAndWaitUntilFinished("editable.value = 'abc'; editable.setSelectionRange(3, 3)", nullptr);
    hideViewAndWaitUntilPageUnfocused(test);
    g_assert_false(test->isInputMethodEnabled());

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    waitForCursorAreaAndSurroundingText(test);

    test->clickMouseButton(20, 15);
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_FREE_FORM, WEBKIT_INPUT_HINT_NONE);
}

static void testWebKitInputMethodContextViewFocusOutAndInScriptFocus(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A field focused by script gets the input method back, with the cursor area and the surrounding text, and the
    // on-screen keyboard inhibited.
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("editable.value = 'abc'; editable.setSelectionRange(3, 3)", nullptr);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    hideViewAndWaitUntilPageUnfocused(test);
    g_assert_false(test->isInputMethodEnabled());

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    waitForCursorAreaAndSurroundingText(test);
}

static void testWebKitInputMethodContextViewFocusOutAndInVisible(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A view that stays visible gets no editor state when it gets the focus back, but the input method must still get
    // the cursor area and the surrounding text.
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("editable.value = 'abc'; editable.setSelectionRange(3, 3)", nullptr);
    unfocusViewAndWaitUntilPageUnfocused(test);
    g_assert_false(test->isInputMethodEnabled());

    test->clearInputMethodCounters();
    focusViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    waitForCursorAreaAndSurroundingText(test);
}

static void testWebKitInputMethodContextViewFocusOutAndInVisibleContentEditable(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test, "<div id='editable' contenteditable>abc</div>"))
        return;

    // The same for a contenteditable.
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->runJavaScriptAndWaitUntilFinished("getSelection().collapse(editable.firstChild, 3)", nullptr);
    unfocusViewAndWaitUntilPageUnfocused(test);
    g_assert_false(test->isInputMethodEnabled());

    test->clearInputMethodCounters();
    focusViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    waitForCursorAreaAndSurroundingText(test);
}

static void testWebKitInputMethodContextViewFocusOutAndInShowOnScreenKeyboard(InputMethodTest* test, gconstpointer)
{
    webkit_settings_set_show_on_screen_keyboard_on_view_focus(webkit_web_view_get_settings(test->webView()), TRUE);
    if (!loadFieldForViewFocusTest(test))
        return;

    // With show-on-screen-keyboard-on-view-focus, the field gets the on-screen keyboard back, even if a script
    // focused it.
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    hideViewAndWaitUntilPageUnfocused(test);
    g_assert_false(test->isInputMethodEnabled());

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_NONE);
}

static void testWebKitInputMethodContextViewFocusOutRefocus(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A script focusing the focused field again while the page has no focus does not change anything: the field gets
    // the input method back.
    clickFieldAndWaitUntilInputMethodEnabled(test);
    hideViewAndWaitUntilPageUnfocused(test);
    test->runJavaScriptAndWaitUntilFinished("editable.focus()", nullptr);

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
}

static void testWebKitInputMethodContextViewFocusOutFocusChange(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A script moving the focus while the page has no focus is a focus change by script, even if the focus ends up
    // back on the field the user tapped: the field gets the input method back, with the on-screen keyboard inhibited.
    clickFieldAndWaitUntilInputMethodEnabled(test);
    hideViewAndWaitUntilPageUnfocused(test);
    test->runJavaScriptAndWaitUntilFinished("second.focus(); editable.focus()", nullptr);

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
}

static void testWebKitInputMethodContextViewFocusOutWindowFocusHandler(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A window focus event handler moving the focus when the page gets the focus back is a focus change by script:
    // the new field gets the input method with the on-screen keyboard inhibited, and the embedder sees one focus in.
    clickFieldAndWaitUntilInputMethodEnabled(test);
    test->runJavaScriptAndWaitUntilFinished("addEventListener('focus', () => second.focus())", nullptr);
    hideViewAndWaitUntilPageUnfocused(test);

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'second'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
}

static void testWebKitInputMethodContextViewFocusOutBlur(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A field blurred while the page has no focus does not get the input method back.
    clickFieldAndWaitUntilInputMethodEnabled(test);
    hideViewAndWaitUntilPageUnfocused(test);
    test->runJavaScriptAndWaitUntilFinished("editable.blur()", nullptr);

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement === document.body");
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_false(test->isInputMethodEnabled());
}

static void testWebKitInputMethodContextViewFocusOutRemove(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A field removed while the page has no focus does not get the input method back.
    clickFieldAndWaitUntilInputMethodEnabled(test);
    hideViewAndWaitUntilPageUnfocused(test);
    test->runJavaScriptAndWaitUntilFinished("editable.remove()", nullptr);

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement === document.body");
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_false(test->isInputMethodEnabled());
}

static void testWebKitInputMethodContextViewFocusOutTypeChange(InputMethodTest* test, gconstpointer)
{
    if (!loadFieldForViewFocusTest(test))
        return;

    // A field whose type changes while the page has no focus gets the input method back with its new content type.
    clickFieldAndWaitUntilInputMethodEnabled(test);
    hideViewAndWaitUntilPageUnfocused(test);
    test->runJavaScriptAndWaitUntilFinished("editable.type = 'email'", nullptr);

    test->clearInputMethodCounters();
    showViewAndWaitUntilPageFocused(test);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_EMAIL);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
}

static void testWebKitInputMethodContextBlurWhileViewUnfocused(InputMethodTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip("The view focus can only be changed with the WPE platform API");
        return;
    }

    test->loadHtml("<input id='editable' type='text' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // The page gets a blur event when the view loses the focus, but the field keeps the focus.
    // The input method context gets a single focus out.
    test->clearInputMethodCounters();
    test->setViewFocused(false);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    g_assert_cmpuint(test->focusOutCount(), ==, 1);
    g_assert_false(test->isInputMethodEnabled());

    // Blurring the field while the view is unfocused doesn't send another focus out.
    test->runJavaScriptAndWaitUntilFinished("editable.blur()", nullptr);
    test->waitForPendingInputMethodResetAfterBlur();
    test->assertJavaScriptBecomesTrue("document.activeElement === document.body");
    g_assert_cmpuint(test->focusOutCount(), ==, 1);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
}

static void testWebKitInputMethodContextFocusWhileViewUnfocused(InputMethodTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip("The view focus can only be changed with the WPE platform API");
        return;
    }

    test->loadHtml("<input id='editable' type='text' value='one' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->setViewFocused(false);

    // Focusing and blurring the field while the view is unfocused doesn't notify the input method
    // context of a focus in or out: it never got a focus in. The surrounding text is sent, though,
    // so it is cached.
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("editable.focus()", nullptr);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    test->waitForSurroundingCount(1, 1000);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    test->runJavaScriptAndWaitUntilFinished("editable.blur()", nullptr);
    test->waitForPendingInputMethodResetAfterBlur();
    test->assertJavaScriptBecomesTrue("document.activeElement === document.body");
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->focusOutCount(), ==, 0);

    // Focusing the field again once the view has the focus sends the surrounding text again,
    // although it hasn't changed.
    test->setViewFocused(true);
    test->clearInputMethodCounters();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    test->waitForSurroundingCount(1, 1000);
    g_assert_cmpuint(test->focusInCount(), ==, 1);

    // A field focused while the view is unfocused gets the focus in when the view gets the focus.
    test->unfocusEditableAndWaitUntilInputMethodDisabled();
    test->setViewFocused(false);
    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("editable.focus()", nullptr);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    test->setViewFocused(true);
    test->waitUntilInputMethodEnabled();
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->focusOutCount(), ==, 0);
    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
}
#endif

static const char* navigationPageHTML = "<html><body>"
    "<input id='editable' type='text' spellcheck='false'>"
    "<script>addEventListener('pageshow', event => window.shownFromCache = event.persisted);</script>"
    "</body></html>";

static WebKitTestServer* kServer;

static GUniquePtr<char> transcriptPageHTML(const char* field, unsigned slowKeyDownMilliseconds, bool inFrame);

static void serverCallback(SoupServer*, SoupServerMessage* message, const char* path, GHashTable* query, gpointer)
{
    if (soup_server_message_get_method(message) != SOUP_METHOD_GET) {
        soup_server_message_set_status(message, SOUP_STATUS_NOT_IMPLEMENTED, nullptr);
        return;
    }

    soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
    auto* responseBody = soup_server_message_get_response_body(message);
    if (!g_strcmp0(path, "/transcript-main") || !g_strcmp0(path, "/transcript-frame")) {
        const char* field = query ? static_cast<const char*>(g_hash_table_lookup(query, "field")) : nullptr;
        const char* slow = query ? static_cast<const char*>(g_hash_table_lookup(query, "slow")) : nullptr;
        g_assert_nonnull(field);
        g_assert_nonnull(slow);
        GUniquePtr<char> html;
        if (!g_strcmp0(path, "/transcript-frame"))
            html = transcriptPageHTML(field, parseInteger<unsigned>(StringView::fromLatin1(slow)).value_or(0), true);
        else {
            // The frame comes from another site (localhost against 127.0.0.1), so with site isolation it runs in another
            // web process. It covers the place where the field is in the other transcript runs.
            html.reset(g_strdup_printf("<style>body{margin:0}#frame{position:absolute;left:0;top:0;width:300px;height:60px;margin:0;padding:0;border:0}</style>"
                "<iframe id='frame' src='http://localhost:%u/transcript-frame?field=%s&slow=%s'></iframe>"
                "<script>var replies = {}; var frameReady = false;"
                "addEventListener('message', event => { if (event.data === 'ready') frameReady = true; else replies[event.data.id] = event.data.result; });"
                "</script>", kServer->port(), field, slow));
        }
        auto length = unsafeSpan(html.get()).size();
        soup_message_body_append_take(responseBody, reinterpret_cast<guchar*>(html.release()), length);
        soup_message_body_complete(responseBody);
        return;
    }
    soup_message_body_append(responseBody, SOUP_MEMORY_STATIC, navigationPageHTML, strlen(navigationPageHTML));
    soup_message_body_complete(responseBody);
}

static void testWebKitInputMethodContextFocusBackForwardCache(InputMethodTest* test, gconstpointer)
{
    test->loadURI(kServer->getURIForPath("/one"));
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    test->loadURI(kServer->getURIForPath("/two"));
    test->waitUntilLoadFinished();
    test->waitUntilInputMethodDisabled();

    test->clickMouseButton(20, 20);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    test->waitUntilInputMethodEnabled();

    test->clearInputMethodCounters();
    g_assert_true(webkit_web_view_can_go_back(test->webView()));
    test->goBack();
    test->waitUntilLoadFinished();
    test->assertJavaScriptBecomesTrue("window.shownFromCache");
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");

    g_assert_cmpuint(test->focusOutCount(), ==, 1);
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_true(test->isInputMethodEnabled());
    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
}

static void testWebKitInputMethodContextClickAfterScriptFocus(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable' type='text' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();

    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);

    test->keyStroke(KEY(a));
    test->assertJavaScriptBecomesTrue("document.getElementById('editable').value === 'a'");
    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);

    test->clearInputMethodCounters();
    test->clickMouseButton(20, 20);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");

    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, 0);

    test->clearInputMethodCounters();
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('editable').setSelectionRange(1, 1)", nullptr);
    test->deleteSurrounding(-1, 1);
    test->assertJavaScriptBecomesTrue("document.getElementById('editable').value === ''");
    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, 0);
    g_assert_cmpuint(test->contentTypeNotificationCount(), ==, 0);
}

static void testWebKitInputMethodContextBackForwardCacheWithoutFocus(InputMethodTest* test, gconstpointer)
{
    test->loadURI(kServer->getURIForPath("/one"));
    test->waitUntilLoadFinished();
    test->loadURI(kServer->getURIForPath("/two"));
    test->waitUntilLoadFinished();

    test->clearInputMethodCounters();
    g_assert_true(webkit_web_view_can_go_back(test->webView()));
    test->goBack();
    test->waitUntilLoadFinished();
    test->assertJavaScriptBecomesTrue("window.shownFromCache");
    test->assertJavaScriptBecomesTrue("document.activeElement === document.body");

    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_false(test->isInputMethodEnabled());
}

static void testWebKitInputMethodContextFocusInteraction(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable' type='text' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();

    // Focusing by click is a user interaction, so the on screen keyboard is not inhibited. Check
    // the click landed on the field before waiting, so a miss fails instead of hanging.
    g_assert_false(test->isInputMethodEnabled());
    test->clickMouseButton(20, 20);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    test->waitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, 0);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    // element.focus() is not, which is why the content-type test expects INHIBIT_OSK everywhere.
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->hints() & WEBKIT_INPUT_HINT_INHIBIT_OSK, ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
}

static void testWebKitInputMethodContextContentType(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable' spellcheck='false'></input>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='number' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_NUMBER);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='number' spellcheck='false' pattern='[0-9]*'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_DIGITS);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='text' spellcheck='false' pattern='\\d*'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_DIGITS);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='tel' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_PHONE);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='url' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_URL);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='email' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_EMAIL);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='password' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_PASSWORD);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_PRIVATE | WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='search' spellcheck='false'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_SEARCH);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<input id='editable' type='search' spellcheck='true'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_SEARCH);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_SPELLCHECK | WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='text' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='decimal' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_NUMBER);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='numeric' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_DIGITS);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='tel' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_PHONE);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='email' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_EMAIL);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='url' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_URL);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='search' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_SEARCH);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<div contenteditable id='editable' inputmode='none' spellcheck='false'></div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<textarea id='editable'></textarea>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_SPELLCHECK | WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<textarea id='editable' autocapitalize='none'></textarea>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_SPELLCHECK | WEBKIT_INPUT_HINT_LOWERCASE | WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<textarea id='editable' autocapitalize='sentences'></textarea>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_SPELLCHECK | WEBKIT_INPUT_HINT_UPPERCASE_SENTENCES | WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<textarea id='editable' autocapitalize='words'></textarea>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_SPELLCHECK | WEBKIT_INPUT_HINT_UPPERCASE_WORDS | WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    test->loadHtml("<textarea id='editable' autocapitalize='characters'></textarea>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_SPELLCHECK | WEBKIT_INPUT_HINT_UPPERCASE_CHARS | WEBKIT_INPUT_HINT_INHIBIT_OSK);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();
}

#if ENABLE(WPE_PLATFORM)
static void testWebKitInputMethodContextPlatformHints(InputMethodTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip("The WPE legacy API has no platform input method context");
        return;
    }

    // A web view created without a display uses the mock one, which keeps its platform input method context.
    GRefPtr<WebKitWebView> webView = adoptGRef(WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, nullptr)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    auto* context = webkit_web_view_get_input_method_context(webView.get());
    auto* platformContext = WPE_INPUT_METHOD_CONTEXT(g_object_get_data(G_OBJECT(webkit_web_view_get_wpe_view(webView.get())), "wpe-mock-input-method-context"));
    g_assert_nonnull(platformContext);

    // Hints without SPELLCHECK, including the initial ones, mean that spell checking is disabled.
    g_assert_cmpuint(wpe_input_method_context_get_input_hints(platformContext), ==, WPE_INPUT_HINT_NO_SPELLCHECK);
    webkit_input_method_context_set_input_hints(context, WEBKIT_INPUT_HINT_SPELLCHECK);
    g_assert_cmpuint(wpe_input_method_context_get_input_hints(platformContext), ==, WPE_INPUT_HINT_SPELLCHECK);
    webkit_input_method_context_set_input_hints(context, WEBKIT_INPUT_HINT_LOWERCASE);
    g_assert_cmpuint(wpe_input_method_context_get_input_hints(platformContext), ==, WPE_INPUT_HINT_NO_SPELLCHECK | WPE_INPUT_HINT_LOWERCASE);
}

static void testWebKitInputMethodContextPlatformSetSelection(InputMethodTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip("The WPE legacy API has no platform input method context");
        return;
    }

    GRefPtr<WebKitWebView> webView = adoptGRef(WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, nullptr)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    auto* context = webkit_web_view_get_input_method_context(webView.get());
    auto* platformContext = WPE_INPUT_METHOD_CONTEXT(g_object_get_data(G_OBJECT(webkit_web_view_get_wpe_view(webView.get())), "wpe-mock-input-method-context"));
    g_assert_nonnull(platformContext);

    // A selection set by the platform input method context reaches the web view's context as it was given.
    struct Selection {
        int start { 0 };
        int end { 0 };
        unsigned count { 0 };
    } selection;
    auto handlerID = g_signal_connect(context, "set-selection", G_CALLBACK(+[](WebKitInputMethodContext*, int start, int end, Selection* selection) {
        selection->start = start;
        selection->end = end;
        selection->count++;
    }), &selection);
    g_signal_emit_by_name(platformContext, "set-selection", -3, 2, nullptr);
    g_signal_handler_disconnect(context, handlerID);
    g_assert_cmpuint(selection.count, ==, 1);
    g_assert_cmpint(selection.start, ==, -3);
    g_assert_cmpint(selection.end, ==, 2);
}

static void testWebKitInputMethodContextPlatformEditsInOtherUnits(InputMethodTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip("The WPE legacy API has no platform input method context");
        return;
    }

    GRefPtr<WebKitWebView> webView = adoptGRef(WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, nullptr)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    auto* context = webkit_web_view_get_input_method_context(webView.get());
    auto* platformContext = WPE_INPUT_METHOD_CONTEXT(g_object_get_data(G_OBJECT(webkit_web_view_get_wpe_view(webView.get())), "wpe-mock-input-method-context"));
    g_assert_nonnull(platformContext);

    // An edit counted in code points or bytes by the platform input method context reaches the web view's context
    // on the signal of the same unit, as it was given. The four signals take two integers.
    struct Edit {
        int first { 0 };
        int second { 0 };
        unsigned count { 0 };
    };
    static const std::array<const char*, 6> signalNames = { "delete-surrounding", "delete-surrounding-code-points", "delete-surrounding-bytes", "set-selection", "set-selection-code-points", "set-selection-bytes" };
    std::array<Edit, 6> edits;
    std::array<gulong, 6> handlerIDs;
    for (unsigned i = 0; i < signalNames.size(); ++i) {
        handlerIDs[i] = g_signal_connect(context, signalNames[i], G_CALLBACK(+[](WebKitInputMethodContext*, int first, int second, Edit* edit) {
            edit->first = first;
            edit->second = second;
            edit->count++;
        }), &edits[i]);
    }
    for (unsigned i = 0; i < signalNames.size(); ++i) {
        if (!g_strcmp0(signalNames[i], "delete-surrounding") || !g_strcmp0(signalNames[i], "set-selection"))
            continue;
        g_signal_emit_by_name(platformContext, signalNames[i], -4 - static_cast<int>(i), 2 + static_cast<int>(i), nullptr);
        for (unsigned j = 0; j < signalNames.size(); ++j) {
            if (!g_strcmp0(signalNames[j], "delete-surrounding") || !g_strcmp0(signalNames[j], "set-selection")) {
                g_assert_cmpuint(edits[j].count, ==, 0);
                continue;
            }
            g_assert_cmpuint(edits[j].count, ==, j <= i ? 1 : 0);
        }
        g_assert_cmpint(edits[i].first, ==, -4 - static_cast<int>(i));
        g_assert_cmpint(edits[i].second, ==, 2 + static_cast<int>(i));
    }
    for (auto handlerID : handlerIDs)
        g_signal_handler_disconnect(context, handlerID);
}
#endif

static void testWebKitInputMethodContextStateRequestWithoutField(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();

    // With no editable element focused there is nothing to answer with, and the request fails at once.
    test->requestState();
    test->waitForStateRequestToFail(G_IO_ERROR_NOT_FOUND);

    // A cancelled request ends as cancelled.
    test->focusEditableAndWaitUntilInputMethodEnabled();
    GRefPtr<GCancellable> cancellable = adoptGRef(g_cancellable_new());
    test->requestState(cancellable.get());
    g_cancellable_cancel(cancellable.get());
    test->waitForStateRequestToFail(G_IO_ERROR_CANCELLED);
    test->assertStateRequestsEndedOnce();
}

static void testWebKitInputMethodContextStateRequestContextReplaced(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // A request still open when the web view stops using the context fails.
    test->requestState();
    webkit_web_view_set_input_method_context(test->webView(), nullptr);
    test->waitForStateRequestToFail(G_IO_ERROR_NOT_FOUND);

    // And so does one made on a context that no web view uses.
    test->requestState();
    test->waitForStateRequestToFail(G_IO_ERROR_NOT_FOUND);
    test->assertStateRequestsEndedOnce();

    webkit_web_view_set_input_method_context(test->webView(), WEBKIT_INPUT_METHOD_CONTEXT(test->m_context.get()));
}

static void testWebKitInputMethodContextStateRequestFieldLosesFocus(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // The request waits behind a key, and the page's handler for that key moves the focus out of the field: the
    // request fails instead of staying open or being answered for nothing.
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('editable').addEventListener('keydown', event => event.target.blur())", nullptr);
    test->keyStroke(KEY(a));
    test->requestState();
    test->waitForStateRequestToFail(G_IO_ERROR_NOT_FOUND);
    test->assertStateRequestsEndedOnce();
    test->waitUntilInputMethodDisabled();
}

static void testWebKitInputMethodContextStateRequestWebProcessExits(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // A request the web process never answers fails when the process exits.
    test->requestState();
    test->m_expectedWebProcessCrash = true;
    webkit_web_view_terminate_web_process(test->webView());
    test->waitForStateRequestToFail(G_IO_ERROR_FAILED);

    // And one made with no web process fails at once.
    test->requestState();
    test->waitForStateRequestToFail(G_IO_ERROR_FAILED);
    test->assertStateRequestsEndedOnce();
}

static void testWebKitInputMethodContextStateRequestCancelledWhileWaiting(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();

    // The request waits behind a key the page takes a second to handle. Cancelling it ends it at once.
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('editable').addEventListener('keydown', () => { for (let end = performance.now() + 1000; performance.now() < end;) { } }, { once: true })", nullptr);
    test->keyStroke(KEY(a));
    GRefPtr<GCancellable> cancellable = adoptGRef(g_cancellable_new());
    // The cancelled request doesn't keep its cancellable alive once it is dropped.
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(cancellable.get()));
    test->requestState(cancellable.get());
    test->runMainLoopWithTimeout(50);
    g_cancellable_cancel(cancellable.get());
    test->runMainLoopWithTimeout(100);
    g_assert_cmpuint(test->m_stateRequests.last()->callbackCount, ==, 1);
    test->waitForStateRequestToFail(G_IO_ERROR_CANCELLED);
    test->assertStateRequestsEndedOnce();
    // Let the page handle the key and answer the cancelled request.
    test->runMainLoopWithTimeout(1000);

    // A request made with a cancellable already cancelled ends at once too.
    test->requestState(cancellable.get());
    test->waitForStateRequestToFail(G_IO_ERROR_CANCELLED);
    test->assertStateRequestsEndedOnce();
}

// A request that asks again from its callback, once.
struct RetryingStateRequest {
    unsigned callbackCount { 0 };
    GUniquePtr<GError> firstError;
    GUniquePtr<GError> secondError;
};

static void retryingStateRequestCallback(GObject* context, GAsyncResult* result, gpointer userData)
{
    auto* request = static_cast<RetryingStateRequest*>(userData);
    GUniqueOutPtr<char> text;
    GUniqueOutPtr<GError> error;
    webkit_input_method_context_request_surrounding_finish(WEBKIT_INPUT_METHOD_CONTEXT(context), result, &text.outPtr(), nullptr, nullptr, &error.outPtr());
    if (request->callbackCount++) {
        request->secondError.reset(error.release());
        return;
    }
    request->firstError.reset(error.release());
    webkit_input_method_context_request_surrounding(WEBKIT_INPUT_METHOD_CONTEXT(context), nullptr, retryingStateRequestCallback, request);
}

static void waitForRetryingStateRequestToFail(InputMethodTest* test, RetryingStateRequest& request)
{
    for (unsigned i = 0; i < 150 && request.callbackCount < 2; ++i)
        test->runMainLoopWithTimeout(20);
    g_assert_cmpuint(request.callbackCount, ==, 2);
    g_assert_error(request.firstError.get(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
    g_assert_error(request.secondError.get(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
}

static void testWebKitInputMethodContextStateRequestRetriedAfterFocusLost(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    auto* context = WEBKIT_INPUT_METHOD_CONTEXT(test->m_context.get());

    // The field loses the focus while the request waits behind a key. A request made again from the callback of the
    // failed one fails too, instead of waiting for the next field to be focused.
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('editable').addEventListener('keydown', event => event.target.blur(), { once: true })", nullptr);
    test->keyStroke(KEY(a));
    RetryingStateRequest afterFocusLost;
    webkit_input_method_context_request_surrounding(context, nullptr, retryingStateRequestCallback, &afterFocusLost);
    waitForRetryingStateRequestToFail(test, afterFocusLost);
    test->waitUntilInputMethodDisabled();
}

static void testWebKitInputMethodContextStateRequestRetriedAfterContextRemoved(InputMethodTest* test, gconstpointer)
{
    test->loadHtml(testHTML, nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodEnabled();
    auto* context = WEBKIT_INPUT_METHOD_CONTEXT(test->m_context.get());

    // The web view stops using the context, from a main loop source as an embedder's code runs, while the request waits
    // behind a slow key. The request made again from the callback of the failed one fails too.
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('editable').addEventListener('keydown', () => { for (let end = performance.now() + 300; performance.now() < end;) { } }, { once: true })", nullptr);
    test->keyStroke(KEY(b));
    RetryingStateRequest afterContextRemoved;
    webkit_input_method_context_request_surrounding(context, nullptr, retryingStateRequestCallback, &afterContextRemoved);
    g_idle_add([](gpointer webView) -> gboolean {
        webkit_web_view_set_input_method_context(WEBKIT_WEB_VIEW(webView), nullptr);
        return G_SOURCE_REMOVE;
    }, test->webView());
    waitForRetryingStateRequestToFail(test, afterContextRemoved);
    test->runMainLoopWithTimeout(300);

    webkit_web_view_set_input_method_context(test->webView(), context);
}

#if ENABLE(WPE_PLATFORM)
static void testWebKitInputMethodContextPlatformStateRequest(InputMethodTest* test, gconstpointer)
{
    if (!test->m_display) {
        g_test_skip("The WPE legacy API has no platform input method context");
        return;
    }

    GRefPtr<WebKitWebView> webView = adoptGRef(WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, nullptr)));
    test->assertObjectIsDeletedWhenTestFinishes(G_OBJECT(webView.get()));
    auto* platformContext = WPE_INPUT_METHOD_CONTEXT(g_object_get_data(G_OBJECT(webkit_web_view_get_wpe_view(webView.get())), "wpe-mock-input-method-context"));
    g_assert_nonnull(platformContext);

    using Request = InputMethodTest::StateRequest;
    auto requestAndWait = [&](Request& request) {
        wpe_input_method_context_request_surrounding(platformContext, nullptr, [](GObject* context, GAsyncResult* result, gpointer userData) {
            auto* request = static_cast<Request*>(userData);
            request->callbackCount++;
            GUniqueOutPtr<char> text;
            GUniqueOutPtr<GError> error;
            if (wpe_input_method_context_request_surrounding_finish(WPE_INPUT_METHOD_CONTEXT(context), result, &text.outPtr(), &request->cursorIndex, &request->selectionIndex, &error.outPtr()))
                request->text.reset(text.release());
            else
                request->error.reset(error.release());
        }, &request);
        for (unsigned i = 0; i < 150 && !request.callbackCount; ++i)
            test->runMainLoopWithTimeout(20);
        g_assert_cmpuint(request.callbackCount, ==, 1);
    };

    // A request made on the platform input method context is answered by the web view: with its error, because no
    // editable element has the focus in a view without a display.
    Request withoutField;
    requestAndWait(withoutField);
    g_assert_error(withoutField.error.get(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
}
#endif

static void testWebKitInputMethodContextInputMode(InputMethodTest* test, gconstpointer)
{
    // Focus by click, because element.focus() always adds INHIBIT_OSK and would hide inputmode="none".
    auto checkInput = [&](const char* attributes, WebKitInputPurpose purpose, unsigned hints) {
        GUniquePtr<char> html(g_strdup_printf("<input id='editable' spellcheck='false' %s>", attributes));
        test->loadHtml(html.get(), nullptr);
        test->waitUntilLoadFinished();
        test->clickMouseButton(20, 20);
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->waitUntilInputMethodEnabled();
        g_assert_cmpuint(test->purpose(), ==, purpose);
        g_assert_cmpuint(test->hints(), ==, hints);
        test->unfocusEditableAndWaitUntilInputMethodDisabled();
    };

    checkInput("inputmode='numeric'", WEBKIT_INPUT_PURPOSE_DIGITS, 0);
    checkInput("inputmode='decimal'", WEBKIT_INPUT_PURPOSE_NUMBER, 0);
    checkInput("inputmode='tel'", WEBKIT_INPUT_PURPOSE_PHONE, 0);
    checkInput("inputmode='email'", WEBKIT_INPUT_PURPOSE_EMAIL, 0);
    checkInput("inputmode='url'", WEBKIT_INPUT_PURPOSE_URL, 0);
    checkInput("inputmode='search'", WEBKIT_INPUT_PURPOSE_SEARCH, 0);
    checkInput("inputmode='text'", WEBKIT_INPUT_PURPOSE_FREE_FORM, 0);
    checkInput("inputmode='none'", WEBKIT_INPUT_PURPOSE_FREE_FORM, WEBKIT_INPUT_HINT_INHIBIT_OSK);

    // inputmode wins over the purpose derived from the type.
    checkInput("type='email' inputmode='numeric'", WEBKIT_INPUT_PURPOSE_DIGITS, 0);

    // A missing or invalid inputmode keeps the purpose derived from the type.
    checkInput("type='tel'", WEBKIT_INPUT_PURPOSE_PHONE, 0);
    checkInput("type='tel' inputmode='invalid'", WEBKIT_INPUT_PURPOSE_PHONE, 0);

    // A password field keeps its purpose, but inputmode="none" still inhibits the keyboard.
    checkInput("type='password' inputmode='numeric'", WEBKIT_INPUT_PURPOSE_PASSWORD, WEBKIT_INPUT_HINT_PRIVATE);
    checkInput("type='password' inputmode='none'", WEBKIT_INPUT_PURPOSE_PASSWORD, WEBKIT_INPUT_HINT_PRIVATE | WEBKIT_INPUT_HINT_INHIBIT_OSK);
}

static void testWebKitInputMethodContextReadOnly(InputMethodTest* test, gconstpointer)
{
    test->loadHtml("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>"
        "<input id='plain' style='top:0' spellcheck='false'>"
        "<input id='readonly-input' style='top:50px' spellcheck='false' readonly value='readonly'>"
        "<textarea id='readonly-textarea' style='top:100px' spellcheck='false' readonly>readonly</textarea>", nullptr);
    test->waitUntilLoadFinished();

    // A read-only field gets no input method state, which the embedder sees as a focus out. Move
    // from an editable field, so that the focus out is an event to wait for.
    test->clickMouseButton(20, 15);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'plain'");
    test->waitUntilInputMethodEnabled();

    test->clickMouseButton(20, 65);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'readonly-input'");
    test->waitUntilInputMethodDisabled();

    test->clickMouseButton(20, 15);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'plain'");
    test->waitUntilInputMethodEnabled();

    test->clickMouseButton(20, 115);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'readonly-textarea'");
    test->waitUntilInputMethodDisabled();
}

static void testWebKitInputMethodContextReadOnlyChange(InputMethodTest* test, gconstpointer)
{
    for (auto* element : { "<textarea id='editable' spellcheck='false'></textarea>", "<input id='editable' spellcheck='false'>" }) {
        // The button toggles the readonly attribute of the field from its click handler. It does not take the focus.
        GUniquePtr<char> html(g_strdup_printf("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>%s"
            "<button style='top:50px' onmousedown='event.preventDefault()' onclick='editable.toggleAttribute(\"readonly\")'></button>"
            "<script>var editable = document.getElementById('editable')</script>", element));
        test->loadHtml(html.get(), nullptr);
        test->waitUntilLoadFinished();
        test->clickMouseButton(20, 15);
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->waitUntilInputMethodEnabled();
        test->clearInputMethodCounters();

        // A field that becomes read-only gets no input method state, which the embedder sees as a focus out.
        test->clickMouseButton(20, 65);
        test->assertJavaScriptBecomesTrue("editable.readOnly");
        test->waitUntilInputMethodDisabled();
        g_assert_cmpuint(test->focusInCount(), ==, 0);
        g_assert_cmpuint(test->focusOutCount(), ==, 1);

        // A field that becomes editable gets the input method again.
        test->clickMouseButton(20, 65);
        test->assertJavaScriptBecomesTrue("!editable.readOnly");
        test->waitUntilInputMethodEnabled();
        g_assert_cmpuint(test->focusInCount(), ==, 1);
        g_assert_cmpuint(test->focusOutCount(), ==, 1);
        g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
        g_assert_cmpuint(test->hints(), ==, 0);

        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->unfocusEditableAndWaitUntilInputMethodDisabled();
    }
}

static void testWebKitInputMethodContextEnterKeyHint(InputMethodTest* test, gconstpointer)
{
    auto checkElement = [&](const char* element, WebKitInputEnterKeyHint enterKeyHint) {
        test->loadHtml(element, nullptr);
        test->waitUntilLoadFinished();
        test->focusEditableAndWaitUntilInputMethodEnabled();
        g_assert_cmpuint(test->enterKeyHint(), ==, enterKeyHint);
        test->unfocusEditableAndWaitUntilInputMethodDisabled();
    };

    checkElement("<input id='editable' spellcheck='false'>", WEBKIT_INPUT_ENTER_KEY_HINT_UNSPECIFIED);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='enter'>", WEBKIT_INPUT_ENTER_KEY_HINT_ENTER);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='done'>", WEBKIT_INPUT_ENTER_KEY_HINT_DONE);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='go'>", WEBKIT_INPUT_ENTER_KEY_HINT_GO);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='next'>", WEBKIT_INPUT_ENTER_KEY_HINT_NEXT);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='previous'>", WEBKIT_INPUT_ENTER_KEY_HINT_PREVIOUS);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='search'>", WEBKIT_INPUT_ENTER_KEY_HINT_SEARCH);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='send'>", WEBKIT_INPUT_ENTER_KEY_HINT_SEND);

    // The attribute value is case-insensitive, and an invalid value is the same as a missing attribute.
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='SEARCH'>", WEBKIT_INPUT_ENTER_KEY_HINT_SEARCH);
    checkElement("<input id='editable' spellcheck='false' enterkeyhint='invalid'>", WEBKIT_INPUT_ENTER_KEY_HINT_UNSPECIFIED);

    // The hint is independent of the purpose.
    checkElement("<input id='editable' type='search' spellcheck='false'>", WEBKIT_INPUT_ENTER_KEY_HINT_UNSPECIFIED);
    checkElement("<input id='editable' type='email' spellcheck='false' enterkeyhint='send'>", WEBKIT_INPUT_ENTER_KEY_HINT_SEND);

    checkElement("<textarea id='editable' spellcheck='false' enterkeyhint='send'></textarea>", WEBKIT_INPUT_ENTER_KEY_HINT_SEND);
    checkElement("<div id='editable' contenteditable spellcheck='false' enterkeyhint='next'></div>", WEBKIT_INPUT_ENTER_KEY_HINT_NEXT);
}

static void testWebKitInputMethodContextEnterKeyHintFocusChange(InputMethodTest* test, gconstpointer)
{
    // The fields differ only in their enterkeyhint, so the embedder gets no focus out when the focus
    // moves between them, but it should still get the hint of the new field.
    test->loadHtml("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>"
        "<input id='first' style='top:0' spellcheck='false' enterkeyhint='next'>"
        "<input id='second' style='top:50px' spellcheck='false' enterkeyhint='search'>", nullptr);
    test->waitUntilLoadFinished();

    test->clickMouseButton(20, 15);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'first'");
    test->waitUntilInputMethodEnabled();
    g_assert_cmpuint(test->enterKeyHint(), ==, WEBKIT_INPUT_ENTER_KEY_HINT_NEXT);

    test->clickMouseButton(20, 65);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'second'");
    test->waitUntilInputMethodEnabled();
    g_assert_cmpuint(test->enterKeyHint(), ==, WEBKIT_INPUT_ENTER_KEY_HINT_SEARCH);
}

static void testWebKitInputMethodContextInputModeChange(InputMethodTest* test, gconstpointer)
{
    // The button changes the inputmode of the field from its click handler. It does not take the focus.
    auto changeInputModeByClick = [&](const char* inputMode) {
        GUniquePtr<char> script(g_strdup_printf("mode = %s", inputMode));
        test->runJavaScriptAndWaitUntilFinished(script.get(), nullptr);
        test->clickMouseButton(20, 65);
    };

    for (auto* element : { "<textarea id='editable' spellcheck='false'></textarea>", "<input id='editable' spellcheck='false'>", "<div id='editable' contenteditable spellcheck='false'></div>" }) {
        GUniquePtr<char> html(g_strdup_printf("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>%s"
            "<button style='top:50px' onmousedown='event.preventDefault()' "
            "onclick=\"mode === null ? editable.removeAttribute('inputmode') : editable.setAttribute('inputmode', mode)\"></button>"
            "<script>var mode, editable = document.getElementById('editable')</script>", element));
        test->loadHtml(html.get(), nullptr);
        test->waitUntilLoadFinished();
        test->clickMouseButton(20, 15);
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->waitUntilInputMethodEnabled();
        g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
        g_assert_cmpuint(test->hints(), ==, 0);
        test->clearInputMethodCounters();

        changeInputModeByClick("'numeric'");
        test->waitForContentType(WEBKIT_INPUT_PURPOSE_DIGITS, 0);
        changeInputModeByClick("'none'");
        test->waitForContentType(WEBKIT_INPUT_PURPOSE_FREE_FORM, WEBKIT_INPUT_HINT_INHIBIT_OSK);
        changeInputModeByClick("'tel'");
        test->waitForContentType(WEBKIT_INPUT_PURPOSE_PHONE, 0);
        changeInputModeByClick("null");
        test->waitForContentType(WEBKIT_INPUT_PURPOSE_FREE_FORM, 0);

        // The embedder is told about the change of content type only, not about a new focus.
        g_assert_cmpuint(test->focusInCount(), ==, 0);
        g_assert_cmpuint(test->focusOutCount(), ==, 0);
        g_assert_true(test->isInputMethodEnabled());
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->unfocusEditableAndWaitUntilInputMethodDisabled();

        // A change by a script alone is not a user interaction, so the on-screen keyboard is inhibited from
        // then on even though the field was focused by a click. This doesn't close an on-screen keyboard
        // that is already open, but the user may have closed it, and it shouldn't be opened again automatically.
        test->clickMouseButton(20, 15);
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->waitUntilInputMethodEnabled();
        g_assert_cmpuint(test->hints(), ==, 0);
        test->runJavaScriptAndWaitUntilFinished("editable.setAttribute('inputmode', 'numeric')", nullptr);
        test->waitForContentType(WEBKIT_INPUT_PURPOSE_DIGITS, WEBKIT_INPUT_HINT_INHIBIT_OSK);
        test->unfocusEditableAndWaitUntilInputMethodDisabled();

        // A change in a click handler is a user interaction, so the on-screen keyboard is no longer inhibited
        // even though the field was focused programmatically.
        test->runJavaScriptAndWaitUntilFinished("editable.removeAttribute('inputmode')", nullptr);
        test->focusEditableAndWaitUntilInputMethodEnabled();
        g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_INHIBIT_OSK);
        changeInputModeByClick("'numeric'");
        test->waitForContentType(WEBKIT_INPUT_PURPOSE_DIGITS, 0);
        test->unfocusEditableAndWaitUntilInputMethodDisabled();
    }
}

static void testWebKitInputMethodContextTypeChange(InputMethodTest* test, gconstpointer)
{
    // The button toggles the type of the field between password and text from its click handler, like a
    // "show password" button. It does not take the focus.
    for (auto* type : { "password", "text" }) {
        GUniquePtr<char> html(g_strdup_printf("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>"
            "<input id='editable' type='%s' spellcheck='false'>"
            "<button style='top:50px' onmousedown='event.preventDefault()' onclick=\"editable.type = editable.type == 'password' ? 'text' : 'password'\"></button>"
            "<script>var editable = document.getElementById('editable')</script>", type));
        test->loadHtml(html.get(), nullptr);
        test->waitUntilLoadFinished();
        test->clickMouseButton(20, 15);
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->waitUntilInputMethodEnabled();
        bool isPassword = !g_strcmp0(type, "password");
        g_assert_cmpuint(test->purpose(), ==, isPassword ? WEBKIT_INPUT_PURPOSE_PASSWORD : WEBKIT_INPUT_PURPOSE_FREE_FORM);
        g_assert_cmpuint(test->hints(), ==, isPassword ? WEBKIT_INPUT_HINT_PRIVATE : 0);
        test->clearInputMethodCounters();

        // Once the field has been a password field, the input method is asked not to learn from it,
        // even after its password is revealed.
        test->clickMouseButton(20, 65);
        test->waitForContentType(isPassword ? WEBKIT_INPUT_PURPOSE_FREE_FORM : WEBKIT_INPUT_PURPOSE_PASSWORD, WEBKIT_INPUT_HINT_PRIVATE);
        test->clickMouseButton(20, 65);
        test->waitForContentType(isPassword ? WEBKIT_INPUT_PURPOSE_PASSWORD : WEBKIT_INPUT_PURPOSE_FREE_FORM, WEBKIT_INPUT_HINT_PRIVATE);

        // The embedder is told about the change of content type only, not about a new focus.
        g_assert_cmpuint(test->focusInCount(), ==, 0);
        g_assert_cmpuint(test->focusOutCount(), ==, 0);
        g_assert_true(test->isInputMethodEnabled());
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->unfocusEditableAndWaitUntilInputMethodDisabled();
    }

    // The button runs the given script from its click handler. It does not take the focus.
    auto changeByClick = [&](const char* script) {
        GUniquePtr<char> action(g_strdup_printf("action = () => { %s }", script));
        test->runJavaScriptAndWaitUntilFinished(action.get(), nullptr);
        test->clickMouseButton(20, 65);
    };
    auto loadAndFocus = [&](const char* type) {
        GUniquePtr<char> html(g_strdup_printf("<style>*{position:absolute;left:0;width:200px;height:30px;margin:0;padding:0;border:0}</style>"
            "<input id='editable' type='%s' spellcheck='false'>"
            "<button style='top:50px' onmousedown='event.preventDefault()' onclick='action()'></button>"
            "<script>var action, editable = document.getElementById('editable')</script>", type));
        test->loadHtml(html.get(), nullptr);
        test->waitUntilLoadFinished();
        test->clickMouseButton(20, 15);
        test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
        test->waitUntilInputMethodEnabled();
        test->clearInputMethodCounters();
    };

    // inputmode is ignored for a password field, but applies again once the password is revealed.
    loadAndFocus("password");
    changeByClick("editable.setAttribute('inputmode', 'numeric')");
    test->assertJavaScriptBecomesTrue("editable.inputMode === 'numeric'");
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_PASSWORD);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_PRIVATE);
    changeByClick("editable.type = 'text'");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_DIGITS, WEBKIT_INPUT_HINT_PRIVATE);
    changeByClick("editable.removeAttribute('inputmode')");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_FREE_FORM, WEBKIT_INPUT_HINT_PRIVATE);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->focusOutCount(), ==, 0);

    // A revealed password field is still private when it gets the focus again.
    test->unfocusEditableAndWaitUntilInputMethodDisabled();
    test->clickMouseButton(20, 15);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    test->waitUntilInputMethodEnabled();
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, WEBKIT_INPUT_HINT_PRIVATE);
    test->unfocusEditableAndWaitUntilInputMethodDisabled();

    // The purpose follows the other text types, and a field that has never been a password field is not private.
    loadAndFocus("text");
    changeByClick("editable.type = 'email'");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_EMAIL, 0);
    changeByClick("editable.type = 'tel'");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_PHONE, 0);
    changeByClick("editable.type = 'number'");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_NUMBER, 0);
    changeByClick("editable.type = 'url'");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_URL, 0);
    changeByClick("editable.type = 'search'");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_SEARCH, 0);
    changeByClick("editable.type = 'text'");
    test->waitForContentType(WEBKIT_INPUT_PURPOSE_FREE_FORM, 0);
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->focusOutCount(), ==, 0);

    // A field that stops being a text field loses the input method, which the embedder sees as a focus out,
    // and gets it again when it becomes a text field again.
    changeByClick("editable.type = 'checkbox'");
    test->waitUntilInputMethodDisabled();
    g_assert_cmpuint(test->focusInCount(), ==, 0);
    g_assert_cmpuint(test->focusOutCount(), ==, 1);
    changeByClick("editable.type = 'text'");
    test->waitUntilInputMethodEnabled();
    g_assert_cmpuint(test->focusInCount(), ==, 1);
    g_assert_cmpuint(test->focusOutCount(), ==, 1);
    g_assert_cmpuint(test->purpose(), ==, WEBKIT_INPUT_PURPOSE_FREE_FORM);
    g_assert_cmpuint(test->hints(), ==, 0);
    test->assertJavaScriptBecomesTrue("document.activeElement.id === 'editable'");
    test->unfocusEditableAndWaitUntilInputMethodDisabled();
}

// Transcript replay: a recorded sequence of input method calls is played back against a field, as fast as an input
// method sends them, and the text the field ends with is checked. Each transcript runs in a textarea, an input and a
// contenteditable, and once more with a keydown handler slow enough that the key event queue fills up.
//
// One call per line, arguments parsed like a shell command line, so text can be quoted ("hello ").
//   commit TEXT                committed
//   preedit TEXT [CURSOR]      preedit-started (if none is showing) and preedit-changed; CURSOR in code points,
//                              at the end by default
//   preedit-end                preedit-changed with no preedit, then preedit-finished
//   delete OFFSET COUNT        delete-surrounding, in WebKit's units (UTF-16 code units)
//   select START END           set-selection, both counted from the selection start in UTF-16 code units
//   delete-cp OFFSET COUNT     delete-surrounding-code-points
//   delete-bytes OFFSET COUNT  delete-surrounding-bytes
//   select-cp START END        set-selection-code-points
//   select-bytes START END     set-selection-bytes
//   key NAME                   a key press and release that goes through the input method: a single ASCII
//                              character, BackSpace, Return, space, Left, Right or Shift
//   click X Y                  a click at a point of the view (the field is at the top left, 300x60)
//   wait MS                    let the main loop run, as an input method that waits for an answer would
//   script JS                  run in the page after it loads, for example to make it rewrite the field; in the frame
//                              when the field is in a cross-site frame
//   main-script JS             run in the main frame (the same as script unless the field is in a cross-site frame)
//   fields NAMES               the fields to run in (textarea, input, contenteditable); all of them by default
//   expect TEXT                the text the field ends with
//   expect-composition EVENTS  the compositionstart and compositionend events the field got, with their data, for
//                              example "start: end:日本"; "" for none. compositionupdate is left out
//   expect-resets N            the times WebKit reset the input method
//   expect-preedit TEXT        the preedit the input method is left with, "" for none
//   expect-surrounding TEXT N  the surrounding text the input method has right now, with the cursor at byte N, without
//                              letting the main loop run
//   wait-surrounding TEXT N    the same, once the input method gets it, waiting up to 2 seconds
//
// Android InputConnection calls map onto these: commitText → commit; setComposingText → preedit;
// finishComposingText → commit of the composing text, then preedit-end; deleteSurroundingText(before, after) →
// delete -before before+after; setSelection(start, end) → select start-cursor end-cursor; sendKeyEvent → key.
struct InputMethodTranscript {
    const char* name;
    const char* steps;
};

static const InputMethodTranscript inputMethodTranscripts[] = {
    // Vietnamese Telex, as IBus Unikey types it without a preedit: a key that changes the previous letter deletes it
    // and commits the new one. "viet" with "ee" → "ê" and "j" → dot below.
    { "telex-without-preedit", R"T(
        commit v
        commit i
        commit e
        delete -1 1
        commit ê
        delete -1 1
        commit ệ
        commit t
        expect việt
        expect-composition ""
    )T" },
    // A longer Telex phrase, "Tiếng Việt", with the same pattern.
    { "telex-without-preedit-phrase", R"T(
        commit T
        commit i
        commit e
        delete -1 1
        commit ê
        delete -1 1
        commit ế
        commit n
        commit g
        commit " "
        commit V
        commit i
        commit e
        delete -1 1
        commit ê
        delete -1 1
        commit ệ
        commit t
        expect "Tiếng Việt"
        expect-composition ""
    )T" },
    // Telex as preedit-based engines type it: the word is a preedit until it is committed.
    { "telex-with-preedit", R"T(
        preedit v
        preedit vi
        preedit vie
        preedit viê
        preedit việ
        preedit việt
        commit việt
        preedit-end
        commit " "
        expect "việt "
        expect-composition "start: end:việt"
    )T" },
    // Japanese with Mozc: kana, then conversion, then commit.
    { "mozc-convert-and-commit", R"T(
        preedit に
        preedit にほ
        preedit にほん
        preedit 日本 0
        commit 日本
        preedit-end
        expect 日本
        expect-composition "start: end:日本"
    )T" },
    // A click ends the composition, and its text stays. The click is past the end of the text, and inside the view on
    // both ports (the GTK test view is narrower than the field).
    { "preedit-ended-by-click", R"T(
        commit a
        preedit ni
        click 150 50
        expect ani
        expect-composition "start: end:ni"
    )T" },
    // Android LatinIME autocorrection: the word is composed, then replaced by the correction and a space.
    { "latinime-autocorrect", R"T(
        preedit h
        preedit he
        preedit hel
        preedit helo
        commit "hello "
        preedit-end
        expect "hello "
        expect-composition "start: end:hello "
    )T" },
    // A one-time-code form moves the focus to the next field from its input handler (bug 330896). The two fields have the
    // same input method state, so the input method isn't told about the focus change, and keeps a preedit that no
    // longer exists unless WebKit resets it.
    { "page-ends-composition-by-moving-focus", R"T(
        fields input
        script "var second = document.createElement('input'); second.spellcheck = false; second.style.cssText = 'position:absolute;left:0;top:100px'; document.body.append(second); editable.addEventListener('input', () => second.focus());"
        preedit 1
        wait 300
        expect 1
        expect-resets 1
        expect-preedit ""
    )T" },
    // A correction made after the word was committed: delete the word and the space, commit the corrected word.
    { "correction-after-commit", R"T(
        commit helo
        commit " "
        delete -5 5
        commit "hello "
        expect "hello "
        expect-composition ""
    )T" },
    // Deleting an emoji outside the BMP takes two UTF-16 code units.
    { "delete-emoji", R"T(
        commit a😀
        delete -2 2
        commit b
        expect ab
        expect-composition ""
    )T" },
    // A deletion counted in bytes is converted against the text the field has when it is applied: the second one
    // counts the emoji as 4 bytes after the first one removed the "b".
    { "delete-bytes-emoji", R"T(
        commit a😀b
        delete-bytes -1 1
        delete-bytes -4 4
        commit c
        expect ac
        expect-composition ""
        expect-resets 0
    )T" },
    // A deletion counted in code points: a family emoji is 5 of them, 8 UTF-16 code units.
    { "delete-code-points-zwj", R"T(
        commit a👨‍👩‍👧b
        delete-cp -1 1
        delete-cp -5 5
        commit c
        expect ac
        expect-composition ""
        expect-resets 0
    )T" },
    // Deletions after the cursor, in code points and in bytes.
    { "delete-units-after-cursor", R"T(
        commit a😀😀b
        wait 100
        select -6 -6
        wait 100
        delete-cp 2 1
        delete-bytes 0 1
        commit c
        expect a😀c
        expect-composition ""
        expect-resets 0
    )T" },
    // A byte range that ends inside a character deletes the whole character, as a UTF-16 range that splits a
    // surrogate pair does.
    { "delete-bytes-inside-character", R"T(
        commit aéb
        delete-bytes -3 1
        commit c
        expect acb
        expect-composition ""
        expect-resets 0
    )T" },
    // A deletion that starts before the field is refused in every unit.
    { "delete-units-before-start", R"T(
        commit 😀
        delete-cp -2 1
        delete-bytes -5 1
        commit b
        expect 😀b
        expect-composition ""
        expect-resets 0
    )T" },
    // A selection counted in code points.
    { "set-selection-code-points", R"T(
        commit a😀b😀c
        wait 100
        select-cp -3 -1
        wait 100
        commit X
        expect a😀Xc
        expect-composition ""
        expect-resets 0
    )T" },
    // A caret set in bytes, then two deletions of one byte each.
    { "set-selection-bytes-emoji", R"T(
        commit ab😀
        wait 100
        select-bytes -4 -4
        wait 100
        delete-bytes -1 1
        delete-bytes -1 1
        commit c
        expect c😀
        expect-composition ""
        expect-resets 0
    )T" },
    // A byte selection whose ends are inside a character takes the whole character; a caret goes after it.
    { "set-selection-bytes-inside-character", R"T(
        commit a😀b😀
        wait 100
        select-bytes -8 -7
        wait 100
        commit X
        wait 100
        select-bytes 3 3
        commit Y
        expect aXb😀Y
        expect-composition ""
        expect-resets 0
    )T" },
    // Keys the input method lets through are applied in order with its commits.
    { "keys-and-commits", R"T(
        key a
        commit b
        key BackSpace
        commit c
        expect ac
        expect-composition ""
    )T" },
    // A modifier key changes nothing in the field: the edits made after it are in the surrounding text at once too.
    { "modifier-key-then-letter", R"T(
        fields input textarea
        script "editable.value = 'xy'"
        wait-surrounding xy 2
        key Shift
        key H
        expect-surrounding xyH 3
        commit i
        expect-surrounding xyHi 4
        expect xyHi
        expect-composition ""
        expect-resets 1
    )T" },
    // In a long field the surrounding text is a window around the caret, which moves with the edits. That isn't the page
    // changing the field. The first two scripts and the last one change the field, a reset each.
    { "long-field-edits", R"T(
        fields input textarea
        script "editable.value = '0123456789'.repeat(150); editable.setSelectionRange(1500, 1500)"
        wait 100
        commit x
        commit y
        wait 100
        script "editable.setSelectionRange(1, 1)"
        wait 100
        delete 0 1
        commit z
        wait 100
        script "editable.value = editable.value.length + ':' + editable.value.slice(0, 3) + editable.value.slice(-3)"
        expect 1502:0z29xy
        expect-composition ""
        expect-resets 3
    )T" },
    // The input method sees its own edits in the surrounding text at once, before the page reports them.
    { "surrounding-follows-edits", R"T(
        fields input textarea
        script "editable.value = 'xy'"
        wait-surrounding xy 2
        commit ab
        expect-surrounding xyab 4
        delete -1 1
        expect-surrounding xya 3
        commit c
        expect-surrounding xyac 4
        expect xyac
        expect-composition ""
    )T" },
    // Keys the input method lets through are in the surrounding text before its next edit.
    { "surrounding-follows-keys", R"T(
        fields input textarea
        script "editable.value = 'xy'"
        wait-surrounding xy 2
        key a
        commit b
        expect-surrounding xyab 4
        expect xyab
        expect-composition ""
    )T" },
    // A commit the page rejects is in the surrounding text until the page reports it, then it's taken out again. The
    // input method is reset twice: once when the script sets the value, once for the rejected commit.
    { "rejected-commit-is-reported", R"T(
        fields input textarea
        script "editable.maxLength = 2; editable.value = 'xy'"
        wait-surrounding xy 2
        commit a
        expect-surrounding xya 3
        wait-surrounding xy 2
        expect xy
        expect-composition ""
        expect-resets 2
    )T" },
    // A page that rewrites the field on every input, as an input mask does.
    { "page-rewrites-field", R"T(
        fields input textarea
        script "editable.addEventListener('input', () => { editable.value = editable.value.toUpperCase(); })"
        commit a
        commit b
        delete -1 1
        commit c
        expect AC
        expect-composition ""
    )T" },
    // The page changes what the input method committed, so the input method's view of the field is wrong: WebKit
    // resets it.
    { "page-uppercases-commit", R"T(
        fields input textarea
        script "editable.addEventListener('input', () => { editable.value = editable.value.toUpperCase(); })"
        commit a
        expect A
        expect-composition ""
        expect-resets 1
    )T" },
    // Typing words, as keys and as commits, leaves the field as the input method expects it: no reset.
    { "plain-keys-dont-reset", R"T(
        key h
        key i
        key space
        commit you
        commit " "
        wait 100
        key t
        key o
        key o
        key space
        expect "hi you too "
        expect-composition ""
        expect-resets 0
    )T" },
    // The page changes the field during a composition, which ends it: the input method is reset and drops its preedit,
    // and what it commits next goes after the text the page kept. The page changes that commit too.
    { "page-changes-field-during-composition", R"T(
        fields input textarea
        script "editable.addEventListener('input', () => { editable.value = editable.value.toUpperCase(); })"
        preedit ab
        wait 200
        commit c
        expect ABC
        expect-resets 2
        expect-preedit ""
    )T" },
    // Android keyboards move the caret with a delete of nothing (wpe-android's setSelection), then edit there. The
    // input method moved the caret itself, so it isn't reset.
    { "caret-move-by-empty-delete", R"T(
        commit abc
        wait 100
        delete -2 0
        wait 100
        delete 0 1
        wait 100
        commit X
        expect aXc
        expect-composition ""
        expect-resets 0
    )T" },
    // The input method selects text it committed and replaces it, then moves the caret to the start of the field and
    // types there, without waiting for the page in between. It made the selections itself, so it isn't reset.
    { "set-selection-then-commit", R"T(
        commit abcdef
        wait 100
        select -4 -2
        wait 100
        commit X
        select -3 -3
        commit Y
        expect YabXef
        expect-composition ""
        expect-resets 0
    )T" },
    // A caret move alone, as an on-screen keyboard's cursor keys make it.
    { "set-selection-moves-caret", R"T(
        commit abc
        wait 100
        select -2 -2
        wait 100
        commit X
        expect aXbc
        expect-composition ""
        expect-resets 0
    )T" },
    // A position before the start of the field is refused and one after its end is moved to the end; an end before
    // the start selects the same text.
    { "set-selection-out-of-range", R"T(
        commit abc
        wait 100
        select -5 -5
        commit d
        wait 100
        select -1 -3
        commit X
        wait 100
        select 5 5
        commit e
        expect aXde
        expect-composition ""
        expect-resets 0
    )T" },
    // A selection set during a composition removes the composition first and counts from where it started.
    { "set-selection-during-composition", R"T(
        commit ab
        wait 100
        preedit xy
        wait 100
        select -1 -1
        commit Z
        expect aZb
        expect-resets 0
    )T" },
    // The input method asks what the field has: the answer comes after the edits made before the request.
    { "state-request-after-commit", R"T(
        commit ab
        request-state
        expect-state ab 2 2
        commit c
        delete -1 1
        commit d
        request-state
        expect-state abd 3 3
        expect abd
        expect-composition ""
        expect-resets 0
    )T" },
    // The same after keys the input method lets through, which the request waits behind.
    { "state-request-after-keys", R"T(
        key a
        key b
        request-state
        expect-state ab 2 2
        key c
        commit d
        request-state
        expect-state abcd 4 4
        expect abcd
        expect-composition ""
        expect-resets 0
    )T" },
    // The answer is what the page has, not what the edits were predicted to leave: the surrounding text has the
    // rejected commit until the page reports, the answer never has it.
    { "state-request-after-rejected-commit", R"T(
        fields input textarea
        script "editable.maxLength = 2; editable.value = 'xy'"
        wait-surrounding xy 2
        commit a
        expect-surrounding xya 3
        request-state
        expect-state xy 2 2
        expect xy
        expect-composition ""
    )T" },
    // A request with no edits before it is answered too, and so is each of two made together.
    { "state-request-no-edits", R"T(
        request-state
        request-state
        expect-state "" 0 0
        expect-state "" 0 0
        expect ""
        expect-composition ""
        expect-resets 0
    )T" },
    // The answer has the selection the input method set.
    { "state-request-after-set-selection", R"T(
        commit abcdef
        wait 100
        select -5 -3
        request-state
        expect-state abcdef 1 3
        expect abcdef
        expect-composition ""
        expect-resets 0
    )T" },
};

// Transcripts that only make sense with the field in a cross-site frame.
static const InputMethodTranscript crossSiteFrameInputMethodTranscripts[] = {
    // The page moves the focus from the frame's field to a field in the main frame during a composition (bug 330896
    // across processes). The frame's process reports that its field lost the focus, and that resets the input method.
    { "page-moves-focus-out-of-frame", R"T(
        fields input
        main-script "var second = document.createElement('input'); second.spellcheck = false; second.style.cssText = 'position:absolute;left:0;top:100px'; document.body.append(second); addEventListener('message', event => { if (event.data === 'focus-second') second.focus(); });"
        script "editable.addEventListener('input', () => parent.postMessage('focus-second', '*'))"
        preedit 1
        wait 300
        expect 1
        expect-resets 1
        expect-preedit ""
    )T" },
    { "page-removes-frame-during-composition", R"T(
        fields input
        main-script "var second = document.createElement('input'); second.spellcheck = false; second.style.cssText = 'position:absolute;left:0;top:100px'; document.body.append(second); addEventListener('message', event => { if (event.data === 'remove-frame') { frame.remove(); second.focus(); } });"
        script "editable.addEventListener('input', () => parent.postMessage('remove-frame', '*'))"
        preedit 1
        wait 300
        expect-resets 1
        expect-preedit ""
    )T" },
};

static int transcriptNumber(const char* text)
{
    auto number = parseInteger<int>(StringView::fromLatin1(text));
    g_assert_true(number.has_value());
    return *number;
}

static unsigned transcriptKeyval(const char* name)
{
    if (!g_strcmp0(name, "BackSpace"))
        return KEY(BackSpace);
    if (!g_strcmp0(name, "Return"))
        return KEY(Return);
    if (!g_strcmp0(name, "space"))
        return KEY(space);
    if (!g_strcmp0(name, "Left"))
        return KEY(Left);
    if (!g_strcmp0(name, "Right"))
        return KEY(Right);
    if (!g_strcmp0(name, "Shift"))
        return KEY(Shift_L);
    auto nameSpan = unsafeSpan(name);
    g_assert_cmpuint(nameSpan.size(), ==, 1);
    g_assert_true(g_ascii_isprint(nameSpan[0]));
    // Printable ASCII keysyms are the characters themselves.
    return nameSpan[0];
}

// The page a transcript runs in: the field, with its events logged. In a frame, the page also runs the scripts its parent
// posts to it, and posts the results back.
static GUniquePtr<char> transcriptPageHTML(const char* field, unsigned slowKeyDownMilliseconds, bool inFrame)
{
    GUniquePtr<char> element;
    if (!g_strcmp0(field, "contenteditable"))
        element.reset(g_strdup("<div id='editable' contenteditable spellcheck='false'></div>"));
    else
        element.reset(g_strdup_printf("<%s id='editable' spellcheck='false'>%s", field, !g_strcmp0(field, "textarea") ? "</textarea>" : ""));
    return GUniquePtr<char>(g_strdup_printf("<style>body{margin:0}#editable{position:absolute;left:0;top:0;width:300px;height:60px;margin:0;padding:0;border:0;font:16px monospace}</style>%s"
        "<script>var editable = document.getElementById('editable'); var log = [];"
        "editable.addEventListener('keydown', () => { for (let end = performance.now() + %u; performance.now() < end;) { } });"
        "for (let type of ['beforeinput', 'input']) editable.addEventListener(type, event => log.push(event.type + ':' + event.inputType + ':' + (event.data ?? '')));"
        "var compositionLog = [];"
        "for (let type of ['compositionstart', 'compositionend']) editable.addEventListener(type, event => { log.push(event.type + ':' + event.data); compositionLog.push(event.type.substring(11) + ':' + event.data); });"
        "%s</script>", element.get(), slowKeyDownMilliseconds,
        inFrame ? "addEventListener('message', event => { let result; try { result = String((0, eval)(event.data.script)); } catch (exception) { result = 'exception: ' + exception; } parent.postMessage({ id: event.data.id, result }, '*'); });"
            "parent.postMessage('ready', '*');" : ""));
}

// Runs a script in the page that has the field and returns its result as a string. A frame from another site can't be
// reached from the main frame's scripts, so the script is posted to it, and this waits for the answer.
static GUniquePtr<char> transcriptEvaluate(InputMethodTest* test, bool inFrame, const char* script)
{
    if (!inFrame)
        return GUniquePtr<char>(WebViewTest::javascriptResultToCString(test->runJavaScriptAndWaitUntilFinished(script, nullptr)));

    static unsigned lastRequestID;
    unsigned requestID = ++lastRequestID;
    GString* escapedScript = g_string_new(nullptr);
    for (char character : unsafeSpan(script)) {
        if (character == '\\' || character == '"')
            g_string_append_c(escapedScript, '\\');
        g_string_append_c(escapedScript, character);
    }
    GUniquePtr<char> post(g_strdup_printf("frame.contentWindow.postMessage({ id: %u, script: \"%s\" }, '*')", requestID, escapedScript->str));
    g_string_free(escapedScript, TRUE);
    test->runJavaScriptAndWaitUntilFinished(post.get(), nullptr);

    GUniquePtr<char> reply(g_strdup_printf("replies[%u] ?? null", requestID));
    for (unsigned i = 0; i < 200; ++i) {
        auto* result = test->runJavaScriptAndWaitUntilFinished(reply.get(), nullptr);
        if (!WebViewTest::javascriptResultIsNull(result))
            return GUniquePtr<char>(WebViewTest::javascriptResultToCString(result));
        test->runMainLoopWithTimeout(10);
    }
    g_error("The frame didn't answer \"%s\"", script);
    return nullptr;
}

static GUniquePtr<char> transcriptFieldText(InputMethodTest* test, bool inFrame, const char* field)
{
    const char* script = !g_strcmp0(field, "contenteditable")
        ? "editable.textContent.replace(/\\u00a0/g, ' ')" : "editable.value";
    return transcriptEvaluate(test, inFrame, script);
}

// The web processes this process started.
static unsigned webProcessCount()
{
    unsigned count = 0;
    GUniquePtr<char> ownPID(g_strdup_printf("%d", getpid()));
    GDir* proc = g_dir_open("/proc", 0, nullptr);
    g_assert_nonnull(proc);
    while (const char* name = g_dir_read_name(proc)) {
        GUniquePtr<char> statPath(g_build_filename("/proc", name, "stat", nullptr));
        GUniqueOutPtr<char> stat;
        if (!g_file_get_contents(statPath.get(), &stat.outPtr(), nullptr, nullptr))
            continue;
        // "PID (NAME) STATE PPID ...": the name is cut to 15 characters, and has no spaces here.
        GUniquePtr<char*> fields(g_strsplit(stat.get(), " ", 5));
        if (g_strv_length(fields.get()) < 4)
            continue;
        bool isWebProcess = !g_strcmp0(fields.get()[1], "(WebKitWebProces)") || !g_strcmp0(fields.get()[1], "(WPEWebProcess)");
        if (isWebProcess && !g_strcmp0(fields.get()[3], ownPID.get()))
            count++;
    }
    g_dir_close(proc);
    return count;
}

static void enableSiteIsolation(WebKitWebView* webView)
{
    auto* features = webkit_settings_get_all_features();
    auto* siteIsolation = webkit_feature_list_find(features, "SiteIsolation");
    g_assert_nonnull(siteIsolation);
    webkit_settings_set_feature_enabled(webkit_web_view_get_settings(webView), siteIsolation, TRUE);
    webkit_feature_list_unref(features);
}

static bool transcriptSurroundingIs(InputMethodTest* test, const char* text, unsigned cursorIndex)
{
    const char* surroundingText = test->m_context->surroundingText ? test->m_context->surroundingText : "";
    return !g_strcmp0(surroundingText, text) && test->m_context->surroundingCursorIndex == cursorIndex;
}

static void replayInputMethodTranscript(InputMethodTest* test, const InputMethodTranscript& transcript, const char* field, unsigned slowKeyDownMilliseconds, bool inFrame)
{
    // The input method keeps the surrounding text it was last told; forget the previous replay's.
    g_clear_pointer(&test->m_context->surroundingText, g_free);
    test->m_context->surroundingCursorIndex = 0;
    test->m_context->surroundingSelectionIndex = 0;

    if (inFrame) {
        enableSiteIsolation(test->webView());
        GUniquePtr<char> path(g_strdup_printf("/transcript-main?field=%s&slow=%u", field, slowKeyDownMilliseconds));
        test->loadURI(kServer->getURIForPath(path.get()));
        test->waitUntilLoadFinished();
        test->assertJavaScriptBecomesTrue("frameReady");
        // Without site isolation the frame would share the main frame's process, and the run would test nothing new.
        g_assert_cmpuint(webProcessCount(), >=, 2);
        // A click, not a script focus: the field is in a frame from another site.
        test->clickMouseButton(10, 10);
        test->waitUntilInputMethodEnabled();
    } else {
        auto html = transcriptPageHTML(field, slowKeyDownMilliseconds, false);
        test->loadHtml(html.get(), nullptr);
        test->waitUntilLoadFinished();
        test->focusEditableAndWaitUntilInputMethodEnabled();
    }

    GUniquePtr<char> expected;
    GUniquePtr<char> expectedComposition;
    std::optional<unsigned> expectedResets;
    GUniquePtr<char> expectedPreedit;
    auto resetCountAtStart = test->m_context->resetCount;
    GUniquePtr<char*> lines(g_strsplit(transcript.steps, "\n", -1));
    for (unsigned i = 0; lines.get()[i]; ++i) {
        GUniquePtr<char> line(g_strstrip(g_strdup(lines.get()[i])));
        if (!*line || line.get()[0] == '#')
            continue;
        int argc;
        char** argvPointer;
        GUniqueOutPtr<GError> error;
        g_assert_true(g_shell_parse_argv(line.get(), &argc, &argvPointer, &error.outPtr()));
        GUniquePtr<char*> argv(argvPointer);
        const char* command = argv.get()[0];
        if (!g_strcmp0(command, "fields")) {
            // Read by transcriptRunsInField().
        } else if (!g_strcmp0(command, "expect"))
            expected.reset(g_strdup(argv.get()[1]));
        else if (!g_strcmp0(command, "expect-composition"))
            expectedComposition.reset(g_strdup(argc > 1 ? argv.get()[1] : ""));
        else if (!g_strcmp0(command, "expect-resets"))
            expectedResets = transcriptNumber(argv.get()[1]);
        else if (!g_strcmp0(command, "expect-preedit"))
            expectedPreedit.reset(g_strdup(argc > 1 ? argv.get()[1] : ""));
        else if (!g_strcmp0(command, "expect-surrounding") || !g_strcmp0(command, "wait-surrounding")) {
            const char* text = argv.get()[1];
            auto cursorIndex = static_cast<unsigned>(g_ascii_strtoull(argv.get()[2], nullptr, 10));
            if (!g_strcmp0(command, "wait-surrounding")) {
                for (unsigned j = 0; j < 100 && !transcriptSurroundingIs(test, text, cursorIndex); ++j)
                    test->runMainLoopWithTimeout(20);
            }
            if (!transcriptSurroundingIs(test, text, cursorIndex)) {
                g_message("Transcript %s in %s, keydown taking %u ms, line \"%s\": the input method has the surrounding text \"%s\" with the cursor at %u",
                    transcript.name, field, slowKeyDownMilliseconds, line.get(), test->m_context->surroundingText, test->m_context->surroundingCursorIndex);
            }
            g_assert_true(transcriptSurroundingIs(test, text, cursorIndex));
        } else if (!g_strcmp0(command, "script")) {
            if (inFrame)
                transcriptEvaluate(test, inFrame, argv.get()[1]);
            else
                test->runJavaScriptAndWaitUntilFinished(argv.get()[1], nullptr);
        } else if (!g_strcmp0(command, "main-script"))
            test->runJavaScriptAndWaitUntilFinished(argv.get()[1], nullptr);
        else if (!g_strcmp0(command, "commit"))
            g_signal_emit_by_name(test->m_context.get(), "committed", argv.get()[1], nullptr);
        else if (!g_strcmp0(command, "preedit")) {
            bool started = !test->m_context->preedit;
            if (started)
                test->m_context->preedit = g_string_new(argv.get()[1]);
            else
                g_string_assign(test->m_context->preedit, argv.get()[1]);
            test->setPreeditCursorOffset(argc > 2 ? transcriptNumber(argv.get()[2]) : -1);
            if (started)
                g_signal_emit_by_name(test->m_context.get(), "preedit-started", nullptr);
            g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
        } else if (!g_strcmp0(command, "preedit-end")) {
            if (test->m_context->preedit) {
                g_string_free(test->m_context->preedit, TRUE);
                test->m_context->preedit = nullptr;
            }
            test->setPreeditCursorOffset(-1);
            g_signal_emit_by_name(test->m_context.get(), "preedit-changed", nullptr);
            g_signal_emit_by_name(test->m_context.get(), "preedit-finished", nullptr);
        } else if (!g_strcmp0(command, "delete"))
            test->deleteSurrounding(transcriptNumber(argv.get()[1]), transcriptNumber(argv.get()[2]));
        else if (!g_strcmp0(command, "select")) {
            auto start = static_cast<int>(g_ascii_strtoll(argv.get()[1], nullptr, 10));
            auto end = static_cast<int>(g_ascii_strtoll(argv.get()[2], nullptr, 10));
            g_signal_emit_by_name(test->m_context.get(), "set-selection", start, end, nullptr);
        } else if (!g_strcmp0(command, "delete-cp") || !g_strcmp0(command, "delete-bytes")) {
            auto offset = static_cast<int>(g_ascii_strtoll(argv.get()[1], nullptr, 10));
            auto count = static_cast<unsigned>(g_ascii_strtoull(argv.get()[2], nullptr, 10));
            g_signal_emit_by_name(test->m_context.get(), !g_strcmp0(command, "delete-cp") ? "delete-surrounding-code-points" : "delete-surrounding-bytes", offset, count, nullptr);
        } else if (!g_strcmp0(command, "select-cp") || !g_strcmp0(command, "select-bytes")) {
            auto start = static_cast<int>(g_ascii_strtoll(argv.get()[1], nullptr, 10));
            auto end = static_cast<int>(g_ascii_strtoll(argv.get()[2], nullptr, 10));
            g_signal_emit_by_name(test->m_context.get(), !g_strcmp0(command, "select-cp") ? "set-selection-code-points" : "set-selection-bytes", start, end, nullptr);
        } else if (!g_strcmp0(command, "request-state"))
            test->requestState();
        else if (!g_strcmp0(command, "expect-state")) {
            // The answer to the oldest request not checked yet: the text, the cursor and the selection.
            auto& request = test->waitForStateRequest();
            auto cursorIndex = static_cast<unsigned>(g_ascii_strtoull(argv.get()[2], nullptr, 10));
            auto selectionIndex = static_cast<unsigned>(g_ascii_strtoull(argv.get()[3], nullptr, 10));
            g_assert_no_error(request.error.get());
            if (g_strcmp0(request.text.get(), argv.get()[1]) || request.cursorIndex != cursorIndex || request.selectionIndex != selectionIndex) {
                g_message("Transcript %s in %s, keydown taking %u ms, line \"%s\": the request was answered with \"%s\", cursor at %u, selection at %u",
                    transcript.name, field, slowKeyDownMilliseconds, line.get(), request.text.get(), request.cursorIndex, request.selectionIndex);
            }
            g_assert_cmpstr(request.text.get(), ==, argv.get()[1]);
            g_assert_cmpuint(request.cursorIndex, ==, cursorIndex);
            g_assert_cmpuint(request.selectionIndex, ==, selectionIndex);
        } else if (!g_strcmp0(command, "key"))
            test->keyStroke(transcriptKeyval(argv.get()[1]));
        else if (!g_strcmp0(command, "click"))
            test->clickMouseButton(transcriptNumber(argv.get()[1]), transcriptNumber(argv.get()[2]));
        else if (!g_strcmp0(command, "wait"))
            test->runMainLoopWithTimeout(transcriptNumber(argv.get()[1]));
        else
            g_error("Unknown transcript command '%s' in %s", command, transcript.name);
    }
    // Without an expected text, the page removed the field.
    if (expected) {
        // Wait for the field to reach the expected text, then check that it stays there.
        auto text = transcriptFieldText(test, inFrame, field);
        for (unsigned i = 0; i < 100 && g_strcmp0(text.get(), expected.get()); ++i) {
            test->runMainLoopWithTimeout(20);
            text = transcriptFieldText(test, inFrame, field);
        }
        test->runMainLoopWithTimeout(200);
        text = transcriptFieldText(test, inFrame, field);
        if (g_strcmp0(text.get(), expected.get())) {
            auto log = transcriptEvaluate(test, inFrame, "log.join(' | ')");
            g_message("Transcript %s in %s%s, keydown taking %u ms: got \"%s\", expected \"%s\". Events: %s",
                transcript.name, field, inFrame ? " in a cross-site frame" : "", slowKeyDownMilliseconds, text.get(), expected.get(), log.get());
        }
        g_assert_cmpstr(text.get(), ==, expected.get());

        auto composition = transcriptEvaluate(test, inFrame, "compositionLog.join(' ')");
        if (expectedComposition) {
            if (g_strcmp0(composition.get(), expectedComposition.get())) {
                g_message("Transcript %s in %s, keydown taking %u ms: composition events \"%s\", expected \"%s\"",
                    transcript.name, field, slowKeyDownMilliseconds, composition.get(), expectedComposition.get());
            }
            g_assert_cmpstr(composition.get(), ==, expectedComposition.get());
        }
    }
    test->assertStateRequestsEndedOnce();
    if (expectedResets) {
        auto resets = test->m_context->resetCount - resetCountAtStart;
        if (resets != *expectedResets)
            g_message("Transcript %s in %s, keydown taking %u ms: %u resets, expected %u", transcript.name, field, slowKeyDownMilliseconds, resets, *expectedResets);
        g_assert_cmpuint(resets, ==, *expectedResets);
    }
    if (expectedPreedit) {
        const char* preedit = test->m_context->preedit ? test->m_context->preedit->str : "";
        if (g_strcmp0(preedit, expectedPreedit.get()))
            g_message("Transcript %s in %s, keydown taking %u ms: the input method is left with the preedit \"%s\", expected \"%s\"", transcript.name, field, slowKeyDownMilliseconds, preedit, expectedPreedit.get());
        g_assert_cmpstr(preedit, ==, expectedPreedit.get());
    }

    if (test->m_context->preedit) {
        g_string_free(test->m_context->preedit, TRUE);
        test->m_context->preedit = nullptr;
    }
    test->setPreeditCursorOffset(-1);
    // The page may have moved the focus to another field, and a click can already have reset the input method context
    // (GTK does on a button press).
    if (inFrame && expected)
        transcriptEvaluate(test, inFrame, "document.activeElement.blur()");
    test->runJavaScriptAndWaitUntilFinished("document.activeElement.blur()", nullptr);
    if (test->m_context->enabled)
        test->waitUntilInputMethodDisabled();
}

static bool transcriptRunsInField(const InputMethodTranscript& transcript, const char* field)
{
    GUniquePtr<char*> lines(g_strsplit(transcript.steps, "\n", -1));
    for (unsigned i = 0; lines.get()[i]; ++i) {
        GUniquePtr<char> line(g_strstrip(g_strdup(lines.get()[i])));
        GUniquePtr<char*> words(g_strsplit(line.get(), " ", -1));
        if (g_strcmp0(words.get()[0], "fields"))
            continue;
        for (unsigned j = 1; words.get()[j]; ++j) {
            if (!g_strcmp0(words.get()[j], field))
                return true;
        }
        return false;
    }
    return true;
}

// One test per transcript and field, so that each stays within the time a test is given.
struct InputMethodTranscriptRun {
    const InputMethodTranscript& transcript;
    const char* field;
    bool inCrossSiteFrame;
};

static void testWebKitInputMethodContextTranscript(InputMethodTest* test, gconstpointer data)
{
    const auto& run = *static_cast<const InputMethodTranscriptRun*>(data);
    for (unsigned slowKeyDownMilliseconds : { 0, 30 })
        replayInputMethodTranscript(test, run.transcript, run.field, slowKeyDownMilliseconds, run.inCrossSiteFrame);
}

void beforeAll()
{
    kServer = new WebKitTestServer();
    kServer->run(serverCallback);

    InputMethodTest::add("WebKitInputMethodContext", "simple", testWebKitInputMethodContextSimple);
    InputMethodTest::add("WebKitInputMethodContext", "sequence", testWebKitInputMethodContextSequence);
    InputMethodTest::add("WebKitInputMethodContext", "invalid-sequence", testWebKitInputMethodContextInvalidSequence);
    InputMethodTest::add("WebKitInputMethodContext", "cancel-sequence", testWebKitInputMethodContextCancelSequence);
    InputMethodTest::add("WebKitInputMethodContext", "surrounding", testWebKitInputMethodContextSurrounding);
    InputMethodTest::add("WebKitInputMethodContext", "surrounding-long-text", testWebKitInputMethodContextSurroundingLongText);
    InputMethodTest::add("WebKitInputMethodContext", "surrounding-long-text-editable-start", testWebKitInputMethodContextSurroundingLongTextEditableStart);
    InputMethodTest::add("WebKitInputMethodContext", "surrounding-long-text-uncounted-content", testWebKitInputMethodContextSurroundingLongTextUncountedContent);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-contenteditable", testWebKitInputMethodContextDeleteSurroundingContentEditable);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-before-start", testWebKitInputMethodContextDeleteSurroundingBeforeStart);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-utf16", testWebKitInputMethodContextDeleteSurroundingUTF16);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-selection", testWebKitInputMethodContextDeleteSurroundingSelection);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-move-cursor", testWebKitInputMethodContextDeleteSurroundingMoveCursor);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-surrogate-pair", testWebKitInputMethodContextDeleteSurroundingSurrogatePair);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-surrogate-pair-password", testWebKitInputMethodContextDeleteSurroundingSurrogatePairPassword);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-grapheme-cluster", testWebKitInputMethodContextDeleteSurroundingGraphemeCluster);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-prevented", testWebKitInputMethodContextDeleteSurroundingPrevented);
    InputMethodTest::add("WebKitInputMethodContext", "reset", testWebKitInputMethodContextReset);
    InputMethodTest::add("WebKitInputMethodContext", "cursor-area", testWebKitInputMethodContextCursorArea);
    InputMethodTest::add("WebKitInputMethodContext", "preedit-cursor", testWebKitInputMethodContextPreeditCursor);
    InputMethodTest::add("WebKitInputMethodContext", "preedit-cursor-move", testWebKitInputMethodContextPreeditCursorMove);
    InputMethodTest::add("WebKitInputMethodContext", "preedit-cursor-astral", testWebKitInputMethodContextPreeditCursorAstral);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-during-composition", testWebKitInputMethodContextDeleteSurroundingDuringComposition);
    InputMethodTest::add("WebKitInputMethodContext", "delete-surrounding-after-queued-commits", testWebKitInputMethodContextDeleteSurroundingAfterQueuedCommits);
    InputMethodTest::add("WebKitInputMethodContext", "cancel-keeps-queued-commits", testWebKitInputMethodContextCancelKeepsQueuedCommits);
    for (const auto& transcript : inputMethodTranscripts) {
        for (const char* field : { "textarea", "input", "contenteditable" }) {
            if (!transcriptRunsInField(transcript, field))
                continue;
            GUniquePtr<char> testPath(g_strdup_printf("/webkit/WebKitInputMethodContextTranscript/%s/%s", transcript.name, field));
            // Lives as long as the test program.
            auto* run = new InputMethodTranscriptRun { transcript, field, false };
            g_test_add(testPath.get(), InputMethodTest, run, InputMethodTest::setUp, testWebKitInputMethodContextTranscript, InputMethodTest::tearDown);
        }
    }
    // Some transcripts again, with the field in a frame from another site and site isolation on: the edits have to go to
    // the frame's process. One transcript for each kind of edit.
    for (const auto& transcript : inputMethodTranscripts) {
        static constexpr std::array frameTranscripts { "telex-without-preedit", "correction-after-commit", "preedit-ended-by-click", "mozc-convert-and-commit", "keys-and-commits" };
        if (std::ranges::none_of(frameTranscripts, [&](const char* name) { return !g_strcmp0(name, transcript.name); }))
            continue;
        for (const char* field : { "textarea", "input", "contenteditable" }) {
            if (!transcriptRunsInField(transcript, field))
                continue;
            GUniquePtr<char> testPath(g_strdup_printf("/webkit/WebKitInputMethodContextTranscriptSiteIsolation/%s/%s", transcript.name, field));
            // Lives as long as the test program.
            auto* run = new InputMethodTranscriptRun { transcript, field, true };
            g_test_add(testPath.get(), InputMethodTest, run, InputMethodTest::setUp, testWebKitInputMethodContextTranscript, InputMethodTest::tearDown);
        }
    }
    for (const auto& transcript : crossSiteFrameInputMethodTranscripts) {
        for (const char* field : { "textarea", "input", "contenteditable" }) {
            if (!transcriptRunsInField(transcript, field))
                continue;
            GUniquePtr<char> testPath(g_strdup_printf("/webkit/WebKitInputMethodContextTranscriptSiteIsolation/%s/%s", transcript.name, field));
            // Lives as long as the test program.
            auto* run = new InputMethodTranscriptRun { transcript, field, true };
            g_test_add(testPath.get(), InputMethodTest, run, InputMethodTest::setUp, testWebKitInputMethodContextTranscript, InputMethodTest::tearDown);
        }
    }
    InputMethodTest::add("WebKitInputMethodContext", "preedit-over-selection", testWebKitInputMethodContextPreeditOverSelection);
    InputMethodTest::add("WebKitInputMethodContext", "commit-without-preedit", testWebKitInputMethodContextCommitWithoutPreedit);
#if ENABLE(WPE_PLATFORM)
    InputMethodTest::add("WebKitInputMethodContext", "tap-ends-composition", testWebKitInputMethodContextTapEndsComposition);
#endif
#if PLATFORM(GTK) || ENABLE(2022_GLIB_API)
    InputMethodTest::add("WebKitInputMethodContext", "preedit-underlines", testWebKitInputMethodContextPreeditUnderlines);
#endif
    InputMethodTest::add("WebKitInputMethodContext", "focus-change", testWebKitInputMethodContextFocusChange);
    InputMethodTest::add("WebKitInputMethodContext", "focus-blur-refocus", testWebKitInputMethodContextFocusBlurRefocus);
    InputMethodTest::add("WebKitInputMethodContext", "remove-focused-element", testWebKitInputMethodContextRemoveFocusedElement);
    InputMethodTest::add("WebKitInputMethodContext", "blur-refocus-interaction", testWebKitInputMethodContextBlurRefocusInteraction);
#if ENABLE(WPE_PLATFORM)
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-and-in", testWebKitInputMethodContextViewFocusOutAndIn);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-and-in-script-focus", testWebKitInputMethodContextViewFocusOutAndInScriptFocus);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-and-in-visible", testWebKitInputMethodContextViewFocusOutAndInVisible);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-and-in-visible-contenteditable", testWebKitInputMethodContextViewFocusOutAndInVisibleContentEditable);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-and-in-show-on-screen-keyboard", testWebKitInputMethodContextViewFocusOutAndInShowOnScreenKeyboard);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-refocus", testWebKitInputMethodContextViewFocusOutRefocus);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-focus-change", testWebKitInputMethodContextViewFocusOutFocusChange);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-window-focus-handler", testWebKitInputMethodContextViewFocusOutWindowFocusHandler);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-blur", testWebKitInputMethodContextViewFocusOutBlur);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-remove", testWebKitInputMethodContextViewFocusOutRemove);
    InputMethodTest::add("WebKitInputMethodContext", "view-focus-out-type-change", testWebKitInputMethodContextViewFocusOutTypeChange);
    InputMethodTest::add("WebKitInputMethodContext", "blur-while-view-unfocused", testWebKitInputMethodContextBlurWhileViewUnfocused);
    InputMethodTest::add("WebKitInputMethodContext", "focus-while-view-unfocused", testWebKitInputMethodContextFocusWhileViewUnfocused);
#endif
    InputMethodTest::add("WebKitInputMethodContext", "focus-back-forward-cache", testWebKitInputMethodContextFocusBackForwardCache);
    InputMethodTest::add("WebKitInputMethodContext", "back-forward-cache-without-focus", testWebKitInputMethodContextBackForwardCacheWithoutFocus);
    InputMethodTest::add("WebKitInputMethodContext", "click-after-script-focus", testWebKitInputMethodContextClickAfterScriptFocus);
    InputMethodTest::add("WebKitInputMethodContext", "focus-interaction", testWebKitInputMethodContextFocusInteraction);
    InputMethodTest::add("WebKitInputMethodContext", "content-type", testWebKitInputMethodContextContentType);
#if ENABLE(WPE_PLATFORM)
    InputMethodTest::add("WebKitInputMethodContext", "platform-hints", testWebKitInputMethodContextPlatformHints);
    InputMethodTest::add("WebKitInputMethodContext", "platform-set-selection", testWebKitInputMethodContextPlatformSetSelection);
    InputMethodTest::add("WebKitInputMethodContext", "platform-edits-in-other-units", testWebKitInputMethodContextPlatformEditsInOtherUnits);
    InputMethodTest::add("WebKitInputMethodContext", "platform-state-request", testWebKitInputMethodContextPlatformStateRequest);
#endif
    InputMethodTest::add("WebKitInputMethodContext", "state-request-without-field", testWebKitInputMethodContextStateRequestWithoutField);
    InputMethodTest::add("WebKitInputMethodContext", "state-request-context-replaced", testWebKitInputMethodContextStateRequestContextReplaced);
    InputMethodTest::add("WebKitInputMethodContext", "state-request-field-loses-focus", testWebKitInputMethodContextStateRequestFieldLosesFocus);
    InputMethodTest::add("WebKitInputMethodContext", "state-request-web-process-exits", testWebKitInputMethodContextStateRequestWebProcessExits);
    InputMethodTest::add("WebKitInputMethodContext", "state-request-cancelled-while-waiting", testWebKitInputMethodContextStateRequestCancelledWhileWaiting);
    InputMethodTest::add("WebKitInputMethodContext", "state-request-retried-after-focus-lost", testWebKitInputMethodContextStateRequestRetriedAfterFocusLost);
    InputMethodTest::add("WebKitInputMethodContext", "state-request-retried-after-context-removed", testWebKitInputMethodContextStateRequestRetriedAfterContextRemoved);
    InputMethodTest::add("WebKitInputMethodContext", "read-only", testWebKitInputMethodContextReadOnly);
    InputMethodTest::add("WebKitInputMethodContext", "read-only-change", testWebKitInputMethodContextReadOnlyChange);
    InputMethodTest::add("WebKitInputMethodContext", "input-mode", testWebKitInputMethodContextInputMode);
    InputMethodTest::add("WebKitInputMethodContext", "input-mode-change", testWebKitInputMethodContextInputModeChange);
    InputMethodTest::add("WebKitInputMethodContext", "enter-key-hint", testWebKitInputMethodContextEnterKeyHint);
    InputMethodTest::add("WebKitInputMethodContext", "enter-key-hint-focus-change", testWebKitInputMethodContextEnterKeyHintFocusChange);
    InputMethodTest::add("WebKitInputMethodContext", "type-change", testWebKitInputMethodContextTypeChange);
}

void afterAll()
{
    delete kServer;
}
