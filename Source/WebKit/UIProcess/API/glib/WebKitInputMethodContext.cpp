/*
 * Copyright (C) 2019 Igalia S.L.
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
#include "WebKitInputMethodContext.h"

#include "WebKitEnumTypes.h"
#include "WebKitInitialize.h"
#include "WebKitInputMethodContextPrivate.h"
#include "WebKitWebView.h"
#include <gio/gio.h>
#include <glib/gi18n-lib.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/glib/WTFGType.h>

using namespace WebCore;

/**
 * WebKitInputMethodContext:
 * @See_also: #WebKitWebView
 *
 * Base class for input method contexts.
 *
 * WebKitInputMethodContext defines the interface to implement WebKit input methods.
 * The input methods are used by WebKit, when editable content is focused, to map from
 * key events to Unicode character strings.
 *
 * An input method may consume multiple key events in sequence and finally
 * output the composed result. This is called preediting, and an input method
 * may provide feedback about this process by displaying the intermediate
 * composition states as preedit text.
 *
 * Since: 2.28
 */

enum {
    PROP_0,
    PROP_INPUT_PURPOSE,
    PROP_INPUT_HINTS,
    PROP_ENTER_KEY_HINT,
    N_PROPERTIES,
};

static std::array<GParamSpec*, N_PROPERTIES> sObjProperties;

enum {
    PREEDIT_STARTED,
    PREEDIT_CHANGED,
    PREEDIT_FINISHED,

    COMMITTED,

    DELETE_SURROUNDING,
    SET_SELECTION,
    DELETE_SURROUNDING_CODE_POINTS,
    DELETE_SURROUNDING_BYTES,
    SET_SELECTION_CODE_POINTS,
    SET_SELECTION_BYTES,

    LAST_SIGNAL
};

/**
 * WebKitInputMethodUnderline:
 *
 * Range of text in a preedit string to be shown underlined.
 *
 * Since: 2.28
 */

G_DEFINE_BOXED_TYPE(WebKitInputMethodUnderline, webkit_input_method_underline, webkit_input_method_underline_copy, webkit_input_method_underline_free)

const CompositionUnderline& webkitInputMethodUnderlineGetCompositionUnderline(WebKitInputMethodUnderline* underline)
{
    return underline->underline;
}

/**
 * webkit_input_method_underline_new:
 * @start_offset: the start offset in preedit string, in Unicode code points
 * @end_offset: the end offset in preedit string, in Unicode code points
 *
 * Create a new #WebKitInputMethodUnderline for the given range in preedit string
 *
 * Returns: (transfer full): A newly created #WebKitInputMethodUnderline
 *
 * Since: 2.28
 */
WebKitInputMethodUnderline* webkit_input_method_underline_new(unsigned startOffset, unsigned endOffset)
{
    auto* underline = static_cast<WebKitInputMethodUnderline*>(fastMalloc(sizeof(WebKitInputMethodUnderline)));
    new (underline) WebKitInputMethodUnderline(startOffset, endOffset);
    return underline;
}

/**
 * webkit_input_method_underline_copy:
 * @underline: a #WebKitInputMethodUnderline
 *
 * Make a copy of the #WebKitInputMethodUnderline.
 *
 * Returns: (transfer full): A copy of passed in #WebKitInputMethodUnderline
 *
 * Since: 2.28
 */
WebKitInputMethodUnderline* webkit_input_method_underline_copy(WebKitInputMethodUnderline* underline)
{
    g_return_val_if_fail(underline, nullptr);

    auto* copyUnderline = static_cast<WebKitInputMethodUnderline*>(fastMalloc(sizeof(WebKitInputMethodUnderline)));
    new (copyUnderline) WebKitInputMethodUnderline(underline->underline);
    return copyUnderline;
}

/**
 * webkit_input_method_underline_free:
 * @underline: A #WebKitInputMethodUnderline
 *
 * Free the #WebKitInputMethodUnderline.
 *
 * Since: 2.28
 */
void webkit_input_method_underline_free(WebKitInputMethodUnderline* underline)
{
    g_return_if_fail(underline);

    underline->~WebKitInputMethodUnderline();
    fastFree(underline);
}

struct _WebKitInputMethodContextPrivate {
    WebKitWebView* webView;
    WebKitInputPurpose purpose;
    WebKitInputHints hints;
    WebKitInputEnterKeyHint enterKeyHint;
    Function<void(GRefPtr<GTask>&&)> surroundingRequestHandler;
};

static std::array<unsigned, LAST_SIGNAL> signals;

WEBKIT_DEFINE_ABSTRACT_TYPE(WebKitInputMethodContext, webkit_input_method_context, G_TYPE_OBJECT)

/**
 * WebKitInputMethodContextClass:
 * @set_enable_preedit: Called via webkit_input_method_context_set_enable_preedit() to
 *   control the use of the preedit string.
 * @get_preedit: Called via webkit_input_method_context_get_preedit() to
 *   retrieve the text currently being preedited for display at the cursor
 *   position. Any input method which composes complex characters or any
 *   other compositions from multiple sequential key presses should override
 *   this method to provide feedback.
 * @filter_key_event: Called via webkit_input_method_context_filter_key_event() on every
 *   key press or release event. Every non-trivial input method needs to
 *   override this in order to implement the mapping from key events to text.
 *   A return value of %TRUE indicates to the caller that the event was
 *   consumed by the input method. In that case, the #WebKitInputMethodContext::committed
 *   signal should be emitted upon completion of a key sequence to pass the
 *   resulting text back to the editable element. Alternatively, %FALSE may be
 *   returned to indicate that the event wasn’t handled by the input method.
 * @notify_focus_in: Called via webkit_input_method_context_notify_focus_in() when
 *   an editable element of the #WebKitWebView has gained focus.
 * @notify_focus_out: Called via webkit_input_method_context_notify_focus_out() when
 *   an editable element of the #WebKitWebView has lost focus.
 * @notify_cursor_area: Called via webkit_input_method_context_notify_cursor_area()
 *   to inform the input method of the current cursor location relative to
 *   the client window.
 * @notify_surrounding: Called via webkit_input_method_context_notify_surrounding() to
 *   update the context surrounding the cursor. The provided text should not include
 *   the preedit string.
 * @reset: Called via webkit_input_method_context_reset() to signal a change that
 *   requires a reset. An input method that implements preediting
 *   should override this method to clear the preedit state on reset.
 *
 * Since: 2.28
 */

static void webkitInputMethodContextSetProperty(GObject* object, guint propId, const GValue* value, GParamSpec* paramSpec)
{
    WebKitInputMethodContext* context = WEBKIT_INPUT_METHOD_CONTEXT(object);

    switch (propId) {
    case PROP_INPUT_PURPOSE:
        webkit_input_method_context_set_input_purpose(context, static_cast<WebKitInputPurpose>(g_value_get_enum(value)));
        break;
    case PROP_INPUT_HINTS:
        webkit_input_method_context_set_input_hints(context, static_cast<WebKitInputHints>(g_value_get_flags(value)));
        break;
    case PROP_ENTER_KEY_HINT:
        webkit_input_method_context_set_enter_key_hint(context, static_cast<WebKitInputEnterKeyHint>(g_value_get_enum(value)));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, propId, paramSpec);
    }
}

static void webkitInputMethodContextGetProperty(GObject* object, guint propId, GValue* value, GParamSpec* paramSpec)
{
    WebKitInputMethodContext* context = WEBKIT_INPUT_METHOD_CONTEXT(object);

    switch (propId) {
    case PROP_INPUT_PURPOSE:
        g_value_set_enum(value, webkit_input_method_context_get_input_purpose(context));
        break;
    case PROP_INPUT_HINTS:
        g_value_set_flags(value, webkit_input_method_context_get_input_hints(context));
        break;
    case PROP_ENTER_KEY_HINT:
        g_value_set_enum(value, webkit_input_method_context_get_enter_key_hint(context));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, propId, paramSpec);
    }
}

static void webkit_input_method_context_class_init(WebKitInputMethodContextClass* klass)
{
    WebKit::webkitInitialize();

    GObjectClass* gObjectClass = G_OBJECT_CLASS(klass);
    gObjectClass->set_property = webkitInputMethodContextSetProperty;
    gObjectClass->get_property = webkitInputMethodContextGetProperty;

    /**
     * WebKitInputMethodContext:input-purpose:
     *
     * The #WebKitInputPurpose of the input associated with this context.
     *
     * Since: 2.28
     */
    sObjProperties[PROP_INPUT_PURPOSE] =
        g_param_spec_enum(
            "input-purpose",
            nullptr, nullptr,
            WEBKIT_TYPE_INPUT_PURPOSE,
            WEBKIT_INPUT_PURPOSE_FREE_FORM,
            WEBKIT_PARAM_READWRITE);

    /**
     * WebKitInputMethodContext:input-hints:
     *
     * The #WebKitInputHints of the input associated with this context.
     *
     * Since: 2.28
     */
    sObjProperties[PROP_INPUT_HINTS] =
        g_param_spec_flags(
            "input-hints",
            nullptr, nullptr,
            WEBKIT_TYPE_INPUT_HINTS,
            WEBKIT_INPUT_HINT_NONE,
            WEBKIT_PARAM_READWRITE);

    /**
     * WebKitInputMethodContext:enter-key-hint:
     *
     * The #WebKitInputEnterKeyHint of the input associated with this context.
     *
     * Since: 2.56
     */
    sObjProperties[PROP_ENTER_KEY_HINT] =
        g_param_spec_enum(
            "enter-key-hint",
            nullptr, nullptr,
            WEBKIT_TYPE_INPUT_ENTER_KEY_HINT,
            WEBKIT_INPUT_ENTER_KEY_HINT_UNSPECIFIED,
            WEBKIT_PARAM_READWRITE);

    g_object_class_install_properties(gObjectClass, N_PROPERTIES, sObjProperties.data());

    /**
     * WebKitInputMethodContext::preedit-started:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     *
     * Emitted when a new preediting sequence starts.
     *
     * Since: 2.28
     */
    signals[PREEDIT_STARTED] = g_signal_new(
        "preedit-started",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, preedit_started),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 0);

    /**
     * WebKitInputMethodContext::preedit-changed:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     *
     * Emitted whenever the preedit sequence currently being entered has changed.
     * It is also emitted at the end of a preedit sequence, in which case
     * webkit_input_method_context_get_preedit() returns the empty string.
     *
     * Since: 2.28
     */
    signals[PREEDIT_CHANGED] = g_signal_new(
        "preedit-changed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, preedit_changed),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 0);

    /**
     * WebKitInputMethodContext::preedit-finished:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     *
     * Emitted when a preediting sequence has been completed or canceled.
     *
     * Since: 2.28
     */
    signals[PREEDIT_FINISHED] = g_signal_new(
        "preedit-finished",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, preedit_finished),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 0);

    /**
     * WebKitInputMethodContext::committed:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     * @text: the string result
     *
     * Emitted when a complete input sequence has been entered by the user.
     * This can be a single character immediately after a key press or the
     * final result of preediting.
     *
     * Since: 2.28
     */
    signals[COMMITTED] = g_signal_new(
        "committed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, committed),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 1,
        G_TYPE_STRING);

    /**
     * WebKitInputMethodContext::delete-surrounding:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     * @offset: the offset of the text to be deleted from the start of the selection, in UTF-16 code units
     * @n_chars: the number of UTF-16 code units to be deleted
     *
     * Emitted when the input method wants to delete the context surrounding the cursor.
     * If @offset is a negative value, it means a position before the start of the selection,
     * or before the cursor if there is no selection. The text to be deleted can include
     * part of the selection. If @n_chars is 0, nothing is deleted and the cursor is moved
     * by @offset.
     *
     * Both @offset and @n_chars are counted in UTF-16 code units, not in characters:
     * a character outside the Basic Multilingual Plane, like most emoji, counts as 2.
     * Note that the indexes passed to webkit_input_method_context_notify_surrounding() are in bytes instead.
     * An input method that counts in Unicode code points or in UTF-8 bytes should emit
     * #WebKitInputMethodContext::delete-surrounding-code-points or
     * #WebKitInputMethodContext::delete-surrounding-bytes instead of converting the values itself.
     *
     * Since: 2.28
     */
    signals[DELETE_SURROUNDING] = g_signal_new(
        "delete-surrounding",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, delete_surrounding),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_UINT);

    /**
     * WebKitInputMethodContext::set-selection:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     * @start: the offset of the start of the new selection from the start of the current one, in UTF-16 code units
     * @end: the offset of the end of the new selection from the start of the current one, in UTF-16 code units
     *
     * Emitted when the input method wants to move the cursor or to select text.
     * Both @start and @end are counted from the start of the current selection, or from
     * the cursor if there is no selection, like the offset of #WebKitInputMethodContext::delete-surrounding:
     * a negative value means a position before it. If @start and @end are equal the
     * cursor is moved there and nothing is selected. If @end is before @start, the text
     * between them is selected just the same.
     *
     * If there is a preedit string, it is removed first and the offsets are counted
     * from the position where it started; the input method has to emit
     * #WebKitInputMethodContext::preedit-changed again to keep it.
     *
     * A position before the start of the editable text is not valid and the signal is
     * ignored. A position after its end is moved to the end.
     *
     * The change is made in order with the text committed and deleted, and with the
     * key events not handled by the input method: what the input method does next
     * applies to the new selection.
     *
     * Both @start and @end are counted in UTF-16 code units, not in characters:
     * a character outside the Basic Multilingual Plane, like most emoji, counts as 2.
     * Note that the indexes passed to webkit_input_method_context_notify_surrounding() are in bytes instead.
     * An input method that counts in Unicode code points or in UTF-8 bytes should emit
     * #WebKitInputMethodContext::set-selection-code-points or
     * #WebKitInputMethodContext::set-selection-bytes instead of converting the values itself.
     *
     * Since: 2.56
     */
    signals[SET_SELECTION] = g_signal_new(
        "set-selection",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, set_selection),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_INT);

    /**
     * WebKitInputMethodContext::delete-surrounding-code-points:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     * @offset: the offset of the text to be deleted from the start of the selection, in Unicode code points
     * @n_code_points: the number of Unicode code points to be deleted
     *
     * Emitted when the input method wants to delete the context surrounding the cursor.
     * This is the same as #WebKitInputMethodContext::delete-surrounding, but @offset and
     * @n_code_points are counted in Unicode code points, as #GtkIMContext does: a character
     * outside the Basic Multilingual Plane, like most emoji, counts as 1.
     *
     * The values are converted when the deletion is made, using the text the page has
     * then, so they stay right when the text passed to
     * webkit_input_method_context_notify_surrounding() is not up to date.
     *
     * Since: 2.56
     */
    signals[DELETE_SURROUNDING_CODE_POINTS] = g_signal_new(
        "delete-surrounding-code-points",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, delete_surrounding_code_points),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_UINT);

    /**
     * WebKitInputMethodContext::delete-surrounding-bytes:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     * @offset: the offset of the text to be deleted from the start of the selection, in bytes of UTF-8
     * @n_bytes: the number of bytes of UTF-8 to be deleted
     *
     * Emitted when the input method wants to delete the context surrounding the cursor.
     * This is the same as #WebKitInputMethodContext::delete-surrounding, but @offset and
     * @n_bytes are counted in bytes of the text encoded as UTF-8, like the indexes passed to
     * webkit_input_method_context_notify_surrounding() and the lengths of the Wayland
     * text input protocols.
     *
     * The values are converted when the deletion is made, using the text the page has
     * then, so they stay right when the text passed to
     * webkit_input_method_context_notify_surrounding() is not up to date.
     * If the text to be deleted starts or ends inside a character, the whole character is deleted.
     *
     * Since: 2.56
     */
    signals[DELETE_SURROUNDING_BYTES] = g_signal_new(
        "delete-surrounding-bytes",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, delete_surrounding_bytes),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_UINT);

    /**
     * WebKitInputMethodContext::set-selection-code-points:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     * @start: the offset of the start of the new selection from the start of the current one, in Unicode code points
     * @end: the offset of the end of the new selection from the start of the current one, in Unicode code points
     *
     * Emitted when the input method wants to move the cursor or to select text.
     * This is the same as #WebKitInputMethodContext::set-selection, but @start and @end
     * are counted in Unicode code points: a character outside the Basic Multilingual Plane,
     * like most emoji, counts as 1.
     *
     * The values are converted when the selection is set, using the text the page has then.
     *
     * Since: 2.56
     */
    signals[SET_SELECTION_CODE_POINTS] = g_signal_new(
        "set-selection-code-points",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, set_selection_code_points),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_INT);

    /**
     * WebKitInputMethodContext::set-selection-bytes:
     * @context: the #WebKitInputMethodContext on which the signal is emitted
     * @start: the offset of the start of the new selection from the start of the current one, in bytes of UTF-8
     * @end: the offset of the end of the new selection from the start of the current one, in bytes of UTF-8
     *
     * Emitted when the input method wants to move the cursor or to select text.
     * This is the same as #WebKitInputMethodContext::set-selection, but @start and @end
     * are counted in bytes of the text encoded as UTF-8, like the indexes passed to
     * webkit_input_method_context_notify_surrounding().
     *
     * The values are converted when the selection is set, using the text the page has then.
     * If the selection starts or ends inside a character, it includes the whole character;
     * a cursor placed inside a character is moved after it.
     *
     * Since: 2.56
     */
    signals[SET_SELECTION_BYTES] = g_signal_new(
        "set-selection-bytes",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        G_STRUCT_OFFSET(WebKitInputMethodContextClass, set_selection_bytes),
        nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_INT);
}

void webkitInputMethodContextSetWebView(WebKitInputMethodContext* context, WebKitWebView* webView)
{
    context->priv->webView = webView;
}

WebKitWebView* webkitInputMethodContextGetWebView(WebKitInputMethodContext* context)
{
    return context->priv->webView;
}

void webkitInputMethodContextSetSurroundingRequestHandler(WebKitInputMethodContext* context, Function<void(GRefPtr<GTask>&&)>&& handler)
{
    context->priv->surroundingRequestHandler = WTF::move(handler);
}

struct SurroundingRequestResult {
    GUniquePtr<char> text;
    unsigned cursorIndex { 0 };
    unsigned selectionIndex { 0 };
};

void webkitInputMethodContextSurroundingRequestSucceeded(GTask* task, std::span<const char> text, unsigned cursorIndex, unsigned selectionIndex)
{
    auto* result = new SurroundingRequestResult { GUniquePtr<char>(g_strndup(text.data(), text.size())), cursorIndex, selectionIndex };
    g_task_return_pointer(task, result, [](gpointer data) {
        delete static_cast<SurroundingRequestResult*>(data);
    });
}

/**
 * webkit_input_method_context_set_enable_preedit:
 * @context: a #WebKitInputMethodContext
 * @enabled: whether to enable preedit
 *
 * Set whether @context should enable preedit to display feedback.
 *
 * Since: 2.28
 */
void webkit_input_method_context_set_enable_preedit(WebKitInputMethodContext* context, gboolean enabled)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imClass->set_enable_preedit)
        imClass->set_enable_preedit(context, enabled);
}

/**
 * webkit_input_method_context_get_preedit:
 * @context: a #WebKitInputMethodContext
 * @text: (out) (transfer full) (nullable): location to store the preedit string
 * @underlines: (out) (transfer full) (nullable) (element-type WebKitInputMethodUnderline): location to store the underlines as a #GList of #WebKitInputMethodUnderline
 * @cursor_offset: (out) (nullable): location to store the position of cursor in preedit string, in Unicode code points
 *
 * Get the pre-edit string and a list of WebKitInputMethodUnderline.
 *
 * Get the current pre-edit string for the @context, and a list of WebKitInputMethodUnderline to apply to the string.
 * The string will be displayed inserted at @cursor_offset.
 *
 * Since: 2.28
 */
void webkit_input_method_context_get_preedit(WebKitInputMethodContext* context, char** text, GList** underlines, unsigned* cursorOffset)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imClass->get_preedit) {
        imClass->get_preedit(context, text, underlines, cursorOffset);
        return;
    }

    if (text)
        *text = g_strdup("");
    if (underlines)
        *underlines = nullptr;
    if (cursorOffset)
        *cursorOffset = 0;
}

/**
 * webkit_input_method_context_notify_focus_in:
 * @context: a #WebKitInputMethodContext
 *
 * Notify @context that input associated has gained focus.
 *
 * Since: 2.28
 */
void webkit_input_method_context_notify_focus_in(WebKitInputMethodContext* context)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imClass->notify_focus_in)
        imClass->notify_focus_in(context);
}

/**
 * webkit_input_method_context_notify_focus_out:
 * @context: a #WebKitInputMethodContext
 *
 * Notify @context that input associated has lost focus.
 *
 * Since: 2.28
 */
void webkit_input_method_context_notify_focus_out(WebKitInputMethodContext* context)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imClass->notify_focus_out)
        imClass->notify_focus_out(context);
}

/**
 * webkit_input_method_context_notify_cursor_area:
 * @context: a #WebKitInputMethodContext
 * @x: the x coordinate of cursor location
 * @y: the y coordinate of cursor location
 * @width: the width of cursor area
 * @height: the height of cursor area
 *
 * Notify @context that cursor area changed in input associated.
 *
 * Since: 2.28
 */
void webkit_input_method_context_notify_cursor_area(WebKitInputMethodContext* context, int x, int y, int width, int height)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imClass->notify_cursor_area)
        imClass->notify_cursor_area(context, x, y, width, height);
}

/**
 * webkit_input_method_context_notify_surrounding:
 * @context: a #WebKitInputMethodContext
 * @text: text surrounding the insertion point
 * @length: the length of @text, or -1 if @text is nul-terminated
 * @cursor_index: the byte index of the insertion cursor within @text.
 * @selection_index: the byte index of the selection cursor within @text.
 *
 * Notify @context that the context surrounding the cursor has changed.
 *
 * If there's no selection @selection_index is the same as @cursor_index.
 *
 * Since: 2.28
 */
void webkit_input_method_context_notify_surrounding(WebKitInputMethodContext* context, const char* text, int length, unsigned cursorIndex, unsigned selectionIndex)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));
    g_return_if_fail(text || !length);

    IGNORE_CLANG_WARNINGS_BEGIN("unsafe-buffer-usage-in-libc-call")
    if (!text)
        text = "";
    if (length < 0)
        length = strlen(text);
    g_return_if_fail(cursorIndex <= static_cast<unsigned>(length));
    IGNORE_CLANG_WARNINGS_END

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imClass->notify_surrounding)
        imClass->notify_surrounding(context, text, length, cursorIndex, selectionIndex);
}

/**
 * webkit_input_method_context_request_surrounding:
 * @context: a #WebKitInputMethodContext
 * @cancellable: (nullable): a #GCancellable or %NULL to ignore
 * @callback: (scope async) (nullable): a #GAsyncReadyCallback to call when the request ends
 * @user_data: the data to pass to the callback function
 *
 * Asynchronously request the text surrounding the cursor, as the web view has it
 * after everything the input method did before this call.
 *
 * The request takes its place in order with the text committed and deleted, the
 * selections set and the key events not handled by the input method: the answer is
 * what the editable element contains once all of them were applied. That can differ
 * from the text passed to webkit_input_method_context_notify_surrounding() in the
 * meantime, which assumes that the web page takes every change as it is; a web page
 * can reject or rewrite what the input method does. Changes made after this call may
 * or may not be included in the answer.
 *
 * The request always ends, and @callback is called exactly once: with the surrounding
 * text, or with an error. It fails with %G_IO_ERROR_NOT_FOUND if no editable element
 * has the focus, if the element loses the focus before the answer arrives, or if
 * @context is not the input method context of a web view; with %G_IO_ERROR_FAILED if
 * the web process exits before answering; and with %G_IO_ERROR_CANCELLED if
 * @cancellable is cancelled.
 *
 * When the request ends, @callback is called. You can then call
 * webkit_input_method_context_request_surrounding_finish() to get the result.
 *
 * Since: 2.56
 */
void webkit_input_method_context_request_surrounding(WebKitInputMethodContext* context, GCancellable* cancellable, GAsyncReadyCallback callback, gpointer userData)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    GRefPtr<GTask> task = adoptGRef(g_task_new(context, cancellable, callback, userData));
    if (!context->priv->surroundingRequestHandler) {
        g_task_return_new_error(task.get(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "%s", _("The input method context is not used by a web view"));
        return;
    }

    context->priv->surroundingRequestHandler(WTF::move(task));
}

/**
 * webkit_input_method_context_request_surrounding_finish:
 * @context: a #WebKitInputMethodContext
 * @result: a #GAsyncResult
 * @text: (out) (transfer full): location to store the text surrounding the insertion point
 * @cursor_index: (out) (optional): location to store the byte index of the insertion cursor within @text
 * @selection_index: (out) (optional): location to store the byte index of the selection cursor within @text
 * @error: return location for error or %NULL to ignore
 *
 * Finish an asynchronous operation started with webkit_input_method_context_request_surrounding().
 *
 * The values are the ones webkit_input_method_context_notify_surrounding() passes:
 * @text doesn't include the preedit string, and if there's no selection
 * @selection_index is the same as @cursor_index.
 *
 * Returns: %TRUE if the surrounding text was returned, or %FALSE in case of error.
 *
 * Since: 2.56
 */
gboolean webkit_input_method_context_request_surrounding_finish(WebKitInputMethodContext* context, GAsyncResult* result, char** text, guint* cursorIndex, guint* selectionIndex, GError** error)
{
    g_return_val_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context), FALSE);
    g_return_val_if_fail(g_task_is_valid(result, context), FALSE);
    g_return_val_if_fail(text, FALSE);

    std::unique_ptr<SurroundingRequestResult> surrounding(static_cast<SurroundingRequestResult*>(g_task_propagate_pointer(G_TASK(result), error)));
    if (!surrounding)
        return FALSE;

    *text = surrounding->text.release();
    if (cursorIndex)
        *cursorIndex = surrounding->cursorIndex;
    if (selectionIndex)
        *selectionIndex = surrounding->selectionIndex;
    return TRUE;
}

/**
 * webkit_input_method_context_reset:
 * @context: a #WebKitInputMethodContext
 *
 * Reset the @context.
 *
 * This ends any composition in progress: the input method drops its preedit. The context may do
 * this without emitting #WebKitInputMethodContext::preedit-changed or the other preedit signals, so the
 * caller should drop its own copy of the preedit. Where the protocol's reset doesn't make the input
 * method drop its preedit, as with text-input-v3, the context moves the input focus out and back
 * in while a preedit is shown.
 *
 * Since: 2.28
 */
void webkit_input_method_context_reset(WebKitInputMethodContext* context)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imClass->reset)
        imClass->reset(context);
}

/**
 * webkit_input_method_context_get_input_purpose:
 * @context: a #WebKitInputMethodContext
 *
 * Get the value of the #WebKitInputMethodContext:input-purpose property.
 *
 * Returns: the #WebKitInputPurpose of the input associated with @context
 *
 * Since: 2.28
 */
WebKitInputPurpose webkit_input_method_context_get_input_purpose(WebKitInputMethodContext* context)
{
    g_return_val_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context), WEBKIT_INPUT_PURPOSE_FREE_FORM);

    return context->priv->purpose;
}

/**
 * webkit_input_method_context_set_input_purpose:
 * @context: a #WebKitInputMethodContext
 * @purpose: a #WebKitInputPurpose
 *
 * Set the value of the #WebKitInputMethodContext:input-purpose property.
 *
 * Since: 2.28
 */
void webkit_input_method_context_set_input_purpose(WebKitInputMethodContext* context, WebKitInputPurpose purpose)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    if (context->priv->purpose == purpose)
        return;

    context->priv->purpose = purpose;
    g_object_notify_by_pspec(G_OBJECT(context), sObjProperties[PROP_INPUT_PURPOSE]);
}

/**
 * webkit_input_method_context_get_input_hints:
 * @context: a #WebKitInputMethodContext
 *
 * Get the value of the #WebKitInputMethodContext:input-hints property.
 *
 * Returns: the #WebKitInputHints of the input associated with @context
 *
 * Since: 2.28
 */
WebKitInputHints webkit_input_method_context_get_input_hints(WebKitInputMethodContext* context)
{
    g_return_val_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context), WEBKIT_INPUT_HINT_NONE);

    return context->priv->hints;
}

/**
 * webkit_input_method_context_set_input_hints:
 * @context: a #WebKitInputMethodContext
 * @hints: a #WebKitInputHints
 *
 * Set the value of the #WebKitInputMethodContext:input-hints property.
 *
 * Since: 2.28
 */
void webkit_input_method_context_set_input_hints(WebKitInputMethodContext* context, WebKitInputHints hints)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    if (context->priv->hints == hints)
        return;

    context->priv->hints = hints;
    g_object_notify_by_pspec(G_OBJECT(context), sObjProperties[PROP_INPUT_HINTS]);
}

/**
 * webkit_input_method_context_get_enter_key_hint:
 * @context: a #WebKitInputMethodContext
 *
 * Get the value of the #WebKitInputMethodContext:enter-key-hint property.
 *
 * Returns: the #WebKitInputEnterKeyHint of the input associated with @context
 *
 * Since: 2.56
 */
WebKitInputEnterKeyHint webkit_input_method_context_get_enter_key_hint(WebKitInputMethodContext* context)
{
    g_return_val_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context), WEBKIT_INPUT_ENTER_KEY_HINT_UNSPECIFIED);

    return context->priv->enterKeyHint;
}

/**
 * webkit_input_method_context_set_enter_key_hint:
 * @context: a #WebKitInputMethodContext
 * @hint: a #WebKitInputEnterKeyHint
 *
 * Set the value of the #WebKitInputMethodContext:enter-key-hint property.
 *
 * Since: 2.56
 */
void webkit_input_method_context_set_enter_key_hint(WebKitInputMethodContext* context, WebKitInputEnterKeyHint hint)
{
    g_return_if_fail(WEBKIT_IS_INPUT_METHOD_CONTEXT(context));

    if (context->priv->enterKeyHint == hint)
        return;

    context->priv->enterKeyHint = hint;
    g_object_notify_by_pspec(G_OBJECT(context), sObjProperties[PROP_ENTER_KEY_HINT]);
}
