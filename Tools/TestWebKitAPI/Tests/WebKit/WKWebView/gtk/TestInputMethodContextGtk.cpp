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
#include <gtk/gtkimmodule.h>
#include <wtf/Vector.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GUniquePtr.h>

// These tests drive the web view's own input method context (WebKitInputMethodContextImplGtk) through a test GTK input
// method module, so that what GTK input methods do reaches WebKit the way it does for users.

#define TEST_INPUT_METHOD_ID "webkit-test"

typedef struct _TestInputMethod {
    GtkIMContext parent;
    char* surroundingText;
    int surroundingCursorIndex;
    bool hasFocus;
    char* preedit;
    // Like IBus: a reset drops the preedit at once. Otherwise, like GTK's Wayland context, it keeps it.
    bool resetDropsPreedit;
    // An underline on the preedit, in bytes as Pango counts, when the start isn't negative.
    int underlineStart;
    int underlineEnd;
    GString* calls;
} TestInputMethod;

typedef struct _TestInputMethodClass {
    GtkIMContextClass parent;
} TestInputMethodClass;

static GType test_input_method_get_type();
G_DEFINE_TYPE(TestInputMethod, test_input_method, GTK_TYPE_IM_CONTEXT)

// GTK creates an instance for every GtkIMMulticontext. This is the one that last got the focus.
static TestInputMethod* s_inputMethod;

static void testInputMethodFinalize(GObject* object)
{
    auto* inputMethod = reinterpret_cast<TestInputMethod*>(object);
    g_free(inputMethod->surroundingText);
    g_free(inputMethod->preedit);
    g_string_free(inputMethod->calls, TRUE);
    if (s_inputMethod == inputMethod)
        s_inputMethod = nullptr;
    G_OBJECT_CLASS(test_input_method_parent_class)->finalize(object);
}

static void testInputMethodSetSurroundingWithSelection(GtkIMContext* context, const char* text, int length, int cursorIndex, int)
{
    auto* inputMethod = reinterpret_cast<TestInputMethod*>(context);
    g_free(inputMethod->surroundingText);
    inputMethod->surroundingText = length < 0 ? g_strdup(text) : g_strndup(text, length);
    inputMethod->surroundingCursorIndex = cursorIndex;
}

static void testInputMethodLogCall(TestInputMethod* inputMethod, const char* call)
{
    if (inputMethod->calls->len)
        g_string_append_c(inputMethod->calls, ' ');
    g_string_append(inputMethod->calls, call);
}

static void testInputMethodSetPreedit(TestInputMethod* inputMethod, const char* preedit)
{
    bool started = !inputMethod->preedit && preedit;
    bool ended = inputMethod->preedit && !preedit;
    g_free(inputMethod->preedit);
    inputMethod->preedit = g_strdup(preedit);
    if (started)
        g_signal_emit_by_name(inputMethod, "preedit-start");
    g_signal_emit_by_name(inputMethod, "preedit-changed");
    if (ended)
        g_signal_emit_by_name(inputMethod, "preedit-end");
}

static void testInputMethodFocusIn(GtkIMContext* context)
{
    s_inputMethod = reinterpret_cast<TestInputMethod*>(context);
    s_inputMethod->hasFocus = true;
    testInputMethodLogCall(s_inputMethod, "focus-in");
}

static void testInputMethodFocusOut(GtkIMContext* context)
{
    auto* inputMethod = reinterpret_cast<TestInputMethod*>(context);
    inputMethod->hasFocus = false;
    testInputMethodLogCall(inputMethod, "focus-out");
    // GTK's Wayland context drops its preedit when it disables the text input, and says so.
    if (inputMethod->preedit)
        testInputMethodSetPreedit(inputMethod, nullptr);
}

static void testInputMethodReset(GtkIMContext* context)
{
    auto* inputMethod = reinterpret_cast<TestInputMethod*>(context);
    testInputMethodLogCall(inputMethod, "reset");
    if (inputMethod->resetDropsPreedit && inputMethod->preedit)
        testInputMethodSetPreedit(inputMethod, nullptr);
}

static void testInputMethodGetPreeditString(GtkIMContext* context, char** text, PangoAttrList** attributes, int* cursorPosition)
{
    auto* inputMethod = reinterpret_cast<TestInputMethod*>(context);
    const char* preedit = inputMethod->preedit ? inputMethod->preedit : "";
    if (text)
        *text = g_strdup(preedit);
    if (attributes) {
        *attributes = pango_attr_list_new();
        if (inputMethod->underlineStart >= 0) {
            auto* underline = pango_attr_underline_new(PANGO_UNDERLINE_SINGLE);
            underline->start_index = inputMethod->underlineStart;
            underline->end_index = inputMethod->underlineEnd;
            pango_attr_list_insert(*attributes, underline);
        }
    }
    if (cursorPosition)
        *cursorPosition = g_utf8_strlen(preedit, -1);
}

static void test_input_method_init(TestInputMethod* inputMethod)
{
    inputMethod->underlineStart = -1;
    inputMethod->calls = g_string_new(nullptr);
}

static void test_input_method_class_init(TestInputMethodClass* klass)
{
    G_OBJECT_CLASS(klass)->finalize = testInputMethodFinalize;
    auto* contextClass = GTK_IM_CONTEXT_CLASS(klass);
    contextClass->set_surrounding_with_selection = testInputMethodSetSurroundingWithSelection;
    contextClass->focus_in = testInputMethodFocusIn;
    contextClass->focus_out = testInputMethodFocusOut;
    contextClass->reset = testInputMethodReset;
    contextClass->get_preedit_string = testInputMethodGetPreeditString;
}

class InputMethodGtkTest : public WebViewTest {
public:
    MAKE_GLIB_TEST_FIXTURE(InputMethodGtkTest);

    InputMethodGtkTest()
    {
        // GtkIMMulticontext reads the setting when it creates its input method, and again when the setting changes.
        g_object_set(gtk_settings_get_default(), "gtk-im-module", TEST_INPUT_METHOD_ID, nullptr);
        showInWindow();
    }

    ~InputMethodGtkTest()
    {
        g_object_set(gtk_settings_get_default(), "gtk-im-module", nullptr, nullptr);
    }

    template<typename Condition>
    bool waitUntil(const Condition& condition)
    {
        for (unsigned i = 0; i < 100 && !condition(); ++i)
            wait(0.02);
        return condition();
    }

    void focusEditableAndWaitUntilInputMethodFocused()
    {
        runJavaScriptAndWaitUntilFinished("document.getElementById('editable').focus()", nullptr);
        g_assert_true(waitUntil([] {
            return s_inputMethod && s_inputMethod->hasFocus;
        }));
    }

    GUniquePtr<char> fieldText()
    {
        return GUniquePtr<char>(javascriptResultToCString(runJavaScriptAndWaitUntilFinished("document.getElementById('editable').value", nullptr)));
    }

    void waitUntilFieldTextIs(const char* expected)
    {
        waitUntil([&] {
            return !g_strcmp0(fieldText().get(), expected);
        });
        auto text = fieldText();
        g_assert_cmpstr(text.get(), ==, expected);
    }

    // Asks for the surrounding text the way GTK input methods do, until it is the expected one.
    void waitUntilSurroundingIs(const char* expected, int cursorIndex)
    {
        auto surroundingIs = [&] {
            gboolean handled = FALSE;
            g_signal_emit_by_name(s_inputMethod, "retrieve-surrounding", &handled);
            return handled && !g_strcmp0(s_inputMethod->surroundingText, expected) && s_inputMethod->surroundingCursorIndex == cursorIndex;
        };
        waitUntil(surroundingIs);
        g_assert_cmpstr(s_inputMethod->surroundingText, ==, expected);
        g_assert_cmpint(s_inputMethod->surroundingCursorIndex, ==, cursorIndex);
    }

    GUniquePtr<char> editableTextContent()
    {
        return GUniquePtr<char>(javascriptResultToCString(runJavaScriptAndWaitUntilFinished("document.getElementById('editable').textContent", nullptr)));
    }

    void waitUntilEditableTextContentIs(const char* expected)
    {
        auto textContentIs = [&] {
            return !g_strcmp0(editableTextContent().get(), expected);
        };
        waitUntil(textContentIs);
        auto textContent = editableTextContent();
        g_assert_cmpstr(textContent.get(), ==, expected);
    }

    // The pixels of the visible part of the view, to compare two renderings of the same page.
    Vector<uint8_t> snapshotPixels()
    {
        webkit_web_view_get_snapshot(m_webView.get(), WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr, [](GObject* webView, GAsyncResult* result, gpointer userData) {
            auto* test = static_cast<InputMethodGtkTest*>(userData);
            GUniqueOutPtr<GError> error;
            GRefPtr<GdkTexture> texture = adoptGRef(webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(webView), result, &error.outPtr()));
            g_assert_no_error(error.get());
            auto stride = gdk_texture_get_width(texture.get()) * 4;
            test->m_snapshotPixels.resize(stride * gdk_texture_get_height(texture.get()));
            gdk_texture_download(texture.get(), test->m_snapshotPixels.mutableSpan().data(), stride);
            test->quitMainLoop();
        }, this);
        g_main_loop_run(m_mainLoop);
        g_assert_false(m_snapshotPixels.isEmpty());
        return std::exchange(m_snapshotPixels, { });
    }

    Vector<uint8_t> m_snapshotPixels;
};

static void testInputMethodContextGtkCommit(InputMethodGtkTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodFocused();

    g_signal_emit_by_name(s_inputMethod, "commit", "abc");
    test->waitUntilFieldTextIs("abc");
    test->waitUntilSurroundingIs("abc", 3);
}

static void startComposition(InputMethodGtkTest* test)
{
    test->loadHtml("<input id='editable'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodFocused();

    testInputMethodSetPreedit(s_inputMethod, "ka");
    test->waitUntilFieldTextIs("ka");
    g_string_truncate(s_inputMethod->calls, 0);
}

static void testInputMethodContextGtkResetWithPreedit(InputMethodGtkTest* test, gconstpointer)
{
    startComposition(test);

    // A reset that leaves the preedit, like GTK's on Wayland, is followed by a focus out and in, which drops it.
    webkit_input_method_context_reset(webkit_web_view_get_input_method_context(test->webView()));
    g_assert_cmpstr(s_inputMethod->calls->str, ==, "reset focus-out focus-in");
    g_assert_null(s_inputMethod->preedit);
    g_assert_true(s_inputMethod->hasFocus);

    // GNOME Shell commits the open preedit when the text input is disabled, after the reset returns. That text belongs
    // to the composition the reset ended, so commits are ignored for a short time: commit before the time runs out.
    g_signal_emit_by_name(s_inputMethod, "commit", "zz");

    // Neither that commit nor what the input method emitted during the reset reached the page, or it would have ended
    // the composition. The script runs after anything sent to the page before it.
    auto text = test->fieldText();
    g_assert_cmpstr(text.get(), ==, "ka");

    test->wait(0.15);
    g_signal_emit_by_name(s_inputMethod, "commit", "x");
    test->waitUntilFieldTextIs("x");
}

static void testInputMethodContextGtkResetDropsPreedit(InputMethodGtkTest* test, gconstpointer)
{
    startComposition(test);

    // A reset that drops the preedit by itself, like IBus's, needs no focus out.
    s_inputMethod->resetDropsPreedit = true;
    webkit_input_method_context_reset(webkit_web_view_get_input_method_context(test->webView()));
    g_assert_cmpstr(s_inputMethod->calls->str, ==, "reset");
}

static void testInputMethodContextGtkResetWithoutPreedit(InputMethodGtkTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodFocused();
    g_string_truncate(s_inputMethod->calls, 0);

    webkit_input_method_context_reset(webkit_web_view_get_input_method_context(test->webView()));
    g_assert_cmpstr(s_inputMethod->calls->str, ==, "reset");
}

// The page changes the field during a composition, which ends it, so WebKit resets the input method while it shows a
// preedit.
static void testInputMethodContextGtkPageChangesFieldDuringComposition(InputMethodGtkTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodFocused();
    test->runJavaScriptAndWaitUntilFinished("document.getElementById('editable').addEventListener('input', event => { event.target.value = event.target.value.toUpperCase(); })", nullptr);
    g_string_truncate(s_inputMethod->calls, 0);

    testInputMethodSetPreedit(s_inputMethod, "ka");
    test->waitUntilFieldTextIs("KA");
    auto preeditWasDropped = [] {
        return !s_inputMethod->preedit;
    };
    g_assert_true(test->waitUntil(preeditWasDropped));
    g_assert_cmpstr(s_inputMethod->calls->str, ==, "reset focus-out focus-in");

    // Nothing is left of the composition: a click, which ends a composition by confirming its text, adds nothing.
    test->clickMouseButton(100, 15);
    test->wait(0.15);
    auto text = test->fieldText();
    g_assert_cmpstr(text.get(), ==, "KA");

    // The input method goes on after the text the page kept.
    g_signal_emit_by_name(s_inputMethod, "commit", "x");
    test->waitUntilFieldTextIs("KAX");
}

static void testInputMethodContextGtkDeleteSurrounding(InputMethodGtkTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodFocused();

    g_signal_emit_by_name(s_inputMethod, "commit", "abc");
    test->waitUntilSurroundingIs("abc", 3);

    // Backspace as input methods that work on the surrounding text do it.
    gboolean handled = FALSE;
    g_signal_emit_by_name(s_inputMethod, "delete-surrounding", -1, 1, &handled);
    test->waitUntilFieldTextIs("ab");
    g_assert_true(handled);
}

static void testInputMethodContextGtkDeleteSurroundingNextToEmoji(InputMethodGtkTest* test, gconstpointer)
{
    test->loadHtml("<input id='editable'>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodFocused();

    // U+1F600 is one character for GtkIMContext and two UTF-16 code units for the page.
    g_signal_emit_by_name(s_inputMethod, "commit", "ab\xF0\x9F\x98\x80");
    test->waitUntilSurroundingIs("ab\xF0\x9F\x98\x80", 6);

    // Deletes the character before the emoji: one character, two characters before the cursor.
    gboolean handled = FALSE;
    g_signal_emit_by_name(s_inputMethod, "delete-surrounding", -2, 1, &handled);
    test->waitUntilFieldTextIs("a\xF0\x9F\x98\x80");
    g_assert_true(handled);
}

// A contenteditable, because an <input> clips the bottom row of its line, where the preedit underline is painted.
static void loadPreeditUnderlinePage(InputMethodGtkTest* test)
{
    test->loadHtml("<div id='editable' contenteditable spellcheck='false' style='font: 40px monospace; caret-color: transparent'>abcdefgh</div>", nullptr);
    test->waitUntilLoadFinished();
    test->focusEditableAndWaitUntilInputMethodFocused();
    test->runJavaScriptAndWaitUntilFinished("getSelection().collapse(editable.firstChild, 4)", nullptr);
}

static void testInputMethodContextGtkPreeditUnderlineAfterEmoji(InputMethodGtkTest* test, gconstpointer)
{
    // The emoji is committed and the preedit is "ab", with "a" underlined.
    loadPreeditUnderlinePage(test);
    g_signal_emit_by_name(s_inputMethod, "commit", "\xF0\x9F\x98\x80");
    test->waitUntilEditableTextContentIs("abcd\xF0\x9F\x98\x80" "efgh");
    s_inputMethod->underlineStart = 0;
    s_inputMethod->underlineEnd = 1;
    testInputMethodSetPreedit(s_inputMethod, "ab");
    test->waitUntilEditableTextContentIs("abcd\xF0\x9F\x98\x80" "abefgh");
    auto committedEmojiPixels = test->snapshotPixels();

    // The input method drops its preedit when the field loses the focus.
    test->runJavaScriptAndWaitUntilFinished("document.activeElement.blur()", nullptr);
    g_assert_true(test->waitUntil([] {
        return !s_inputMethod->hasFocus && !s_inputMethod->preedit;
    }));

    // The same text, with the emoji in the preedit: Pango puts "a" at byte 4, and the page shows the same underline.
    loadPreeditUnderlinePage(test);
    s_inputMethod->underlineStart = 4;
    s_inputMethod->underlineEnd = 5;
    testInputMethodSetPreedit(s_inputMethod, "\xF0\x9F\x98\x80" "ab");
    test->waitUntilEditableTextContentIs("abcd\xF0\x9F\x98\x80" "abefgh");
    auto preeditEmojiPixels = test->snapshotPixels();

    g_assert_true(committedEmojiPixels == preeditEmojiPixels);
}

void beforeAll()
{
    // The environment variable wins over the setting the tests use.
    g_unsetenv("GTK_IM_MODULE");
    g_io_extension_point_implement(GTK_IM_MODULE_EXTENSION_POINT_NAME, test_input_method_get_type(), TEST_INPUT_METHOD_ID, 0);

    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "commit", testInputMethodContextGtkCommit);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "delete-surrounding", testInputMethodContextGtkDeleteSurrounding);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "delete-surrounding-next-to-emoji", testInputMethodContextGtkDeleteSurroundingNextToEmoji);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "reset-with-preedit", testInputMethodContextGtkResetWithPreedit);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "reset-drops-preedit", testInputMethodContextGtkResetDropsPreedit);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "reset-without-preedit", testInputMethodContextGtkResetWithoutPreedit);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "page-changes-field-during-composition", testInputMethodContextGtkPageChangesFieldDuringComposition);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "preedit-underline-after-emoji", testInputMethodContextGtkPreeditUnderlineAfterEmoji);
}

void afterAll()
{
}
