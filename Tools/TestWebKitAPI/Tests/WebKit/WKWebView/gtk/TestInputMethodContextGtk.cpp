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
#include <wtf/glib/GUniquePtr.h>

// These tests drive the web view's own input method context (WebKitInputMethodContextImplGtk) through a test GTK input
// method module, so that what GTK input methods do reaches WebKit the way it does for users.

#define TEST_INPUT_METHOD_ID "webkit-test"

typedef struct _TestInputMethod {
    GtkIMContext parent;
    char* surroundingText;
    int surroundingCursorIndex;
    bool hasFocus;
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

static void testInputMethodFocusIn(GtkIMContext* context)
{
    s_inputMethod = reinterpret_cast<TestInputMethod*>(context);
    s_inputMethod->hasFocus = true;
}

static void testInputMethodFocusOut(GtkIMContext* context)
{
    reinterpret_cast<TestInputMethod*>(context)->hasFocus = false;
}

static void test_input_method_init(TestInputMethod*)
{
}

static void test_input_method_class_init(TestInputMethodClass* klass)
{
    G_OBJECT_CLASS(klass)->finalize = testInputMethodFinalize;
    auto* contextClass = GTK_IM_CONTEXT_CLASS(klass);
    contextClass->set_surrounding_with_selection = testInputMethodSetSurroundingWithSelection;
    contextClass->focus_in = testInputMethodFocusIn;
    contextClass->focus_out = testInputMethodFocusOut;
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

void beforeAll()
{
    // The environment variable wins over the setting the tests use.
    g_unsetenv("GTK_IM_MODULE");
    g_io_extension_point_implement(GTK_IM_MODULE_EXTENSION_POINT_NAME, test_input_method_get_type(), TEST_INPUT_METHOD_ID, 0);

    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "commit", testInputMethodContextGtkCommit);
    InputMethodGtkTest::add("WebKitInputMethodContextGtk", "delete-surrounding", testInputMethodContextGtkDeleteSurrounding);
}

void afterAll()
{
}
