/*
 * Copyright (C) 2024 Igalia S.L.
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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 * PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "WPEInputMethodContext.h"

#include "WPEDisplayPrivate.h"
#include "WPEEnumTypes.h"
#include <gio/gio.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GWeakPtr.h>
#include <wtf/glib/WTFGType.h>

struct _WPEInputMethodUnderline {
    _WPEInputMethodUnderline(unsigned startOffset, unsigned endOffset)
        : startOffset(startOffset)
        , endOffset(endOffset)
    {
    }

    guint startOffset { 0 };
    guint endOffset { 0 };
    WPEColor color { 0., 0., 0., 1. };
};

/**
 * WPEInputMethodUnderline:
 *
 * Range of text in a preedit string to be shown underlined.
 */

G_DEFINE_BOXED_TYPE(WPEInputMethodUnderline, wpe_input_method_underline, wpe_input_method_underline_copy, wpe_input_method_underline_free)

/**
 * wpe_input_method_underline_new:
 * @start_offset: the start offset in preedit string, in Unicode code points
 * @end_offset: the end offset in preedit string, in Unicode code points
 *
 * Create a new #WPEInputMethodUnderline for the given range in preedit string
 *
 * Returns: (transfer full): A newly created #WPEInputMethodUnderline
 */
WPEInputMethodUnderline* wpe_input_method_underline_new(guint startOffset, guint endOffset)
{
    auto* underline = static_cast<WPEInputMethodUnderline*>(fastMalloc(sizeof(WPEInputMethodUnderline)));
    new (underline) WPEInputMethodUnderline(startOffset, endOffset);
    return underline;
}

/**
 * wpe_input_method_underline_copy:
 * @underline: a #WPEInputMethodUnderline
 *
 * Make a copy of the #WPEInputMethodUnderline.
 *
 * Returns: (transfer full): A copy of passed in #WPEInputMethodUnderline
 */
WPEInputMethodUnderline* wpe_input_method_underline_copy(WPEInputMethodUnderline* underline)
{
    g_return_val_if_fail(underline, nullptr);

    auto* copyUnderline = static_cast<WPEInputMethodUnderline*>(fastMalloc(sizeof(WPEInputMethodUnderline)));
    new (copyUnderline) WPEInputMethodUnderline(*underline);
    return copyUnderline;
}

/**
 * wpe_input_method_underline_free:
 * @underline: A #WPEInputMethodUnderline
 *
 * Free the #WPEInputMethodUnderline.
 */
void wpe_input_method_underline_free(WPEInputMethodUnderline* underline)
{
    g_return_if_fail(underline);

    underline->~WPEInputMethodUnderline();
    fastFree(underline);
}

/**
 * wpe_input_method_underline_get_start_offset:
 * @underline: a #WPEInputMethodUnderline
 *
 * Returns: the underline start offset
 */
guint wpe_input_method_underline_get_start_offset(WPEInputMethodUnderline* underline)
{
    g_return_val_if_fail(underline, 0);

    return underline->startOffset;
}

/**
 * wpe_input_method_underline_get_end_offset:
 * @underline: a #WPEInputMethodUnderline
 *
 * Returns: the underline end offset
 */
guint wpe_input_method_underline_get_end_offset(WPEInputMethodUnderline* underline)
{
    g_return_val_if_fail(underline, 0);

    return underline->endOffset;
}

/**
 * wpe_input_method_underline_set_color:
 * @underline: a #WPEInputMethodUnderline
 * @color: (nullable): a #WPEColor or %NULL
 *
 * Set the color of the underline. If @color is %NULL the foreground text color will be used
 * for the underline too.
 */
void wpe_input_method_underline_set_color(WPEInputMethodUnderline* underline, const WPEColor* color)
{
    g_return_if_fail(underline);

    if (!color)
        return;

    underline->color = *color;
}

/**
 * wpe_input_method_underline_get_color:
 * @underline: a #WPEInputMethodUnderline
 *
 * Returns: the underline color.
 */
const WPEColor* wpe_input_method_underline_get_color(WPEInputMethodUnderline* underline)
{
    g_return_val_if_fail(underline, nullptr);

    return &underline->color;
}

struct _WPEInputMethodContextPrivate {
    GWeakPtr<WPEView> view;
    WPEInputPurpose purpose;
    WPEInputHints hints;
    WPEInputEnterKeyHint enterKeyHint;
};

WEBKIT_DEFINE_ABSTRACT_TYPE(WPEInputMethodContext, wpe_input_method_context, G_TYPE_OBJECT)

enum {
    PREEDIT_STARTED,
    PREEDIT_CHANGED,
    PREEDIT_FINISHED,
    COMMITTED,
    DELETE_SURROUNDING,
    SET_SELECTION,
    REQUEST_SURROUNDING,
    DELETE_SURROUNDING_CODE_POINTS,
    DELETE_SURROUNDING_BYTES,
    SET_SELECTION_CODE_POINTS,
    SET_SELECTION_BYTES,
    LAST_SIGNAL
};

enum {
    PROP_0,
    PROP_VIEW,
    PROP_INPUT_PURPOSE,
    PROP_INPUT_HINTS,
    PROP_ENTER_KEY_HINT,
    N_PROPERTIES
};

static std::array<unsigned, LAST_SIGNAL> signals;
static std::array<GParamSpec*, N_PROPERTIES> sObjProperties;

static void wpeInputMethodContextSetProperty(GObject* object, guint propId, const GValue* value, GParamSpec* paramSpec)
{
    auto* ime = WPE_INPUT_METHOD_CONTEXT(object);

    switch (propId) {
    case PROP_VIEW:
        ime->priv->view.reset(WPE_VIEW(g_value_get_object(value)));
        break;
    case PROP_INPUT_PURPOSE:
        wpe_input_method_context_set_input_purpose(ime, static_cast<WPEInputPurpose>(g_value_get_enum(value)));
        break;
    case PROP_INPUT_HINTS:
        wpe_input_method_context_set_input_hints(ime, static_cast<WPEInputHints>(g_value_get_flags(value)));
        break;
    case PROP_ENTER_KEY_HINT:
        wpe_input_method_context_set_enter_key_hint(ime, static_cast<WPEInputEnterKeyHint>(g_value_get_enum(value)));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, propId, paramSpec);
    }
}

static void wpeInputMethodContextGetProperty(GObject* object, guint propId, GValue* value, GParamSpec* paramSpec)
{
    auto* ime = WPE_INPUT_METHOD_CONTEXT(object);

    switch (propId) {
    case PROP_VIEW:
        g_value_set_object(value, wpe_input_method_context_get_view(ime));
        break;
    case PROP_INPUT_PURPOSE:
        g_value_set_enum(value, wpe_input_method_context_get_input_purpose(ime));
        break;
    case PROP_INPUT_HINTS:
        g_value_set_flags(value, wpe_input_method_context_get_input_hints(ime));
        break;
    case PROP_ENTER_KEY_HINT:
        g_value_set_enum(value, wpe_input_method_context_get_enter_key_hint(ime));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, propId, paramSpec);
    }
}

static void wpe_input_method_context_class_init(WPEInputMethodContextClass* klass)
{
    GObjectClass* objectClass = G_OBJECT_CLASS(klass);
    objectClass->set_property = wpeInputMethodContextSetProperty;
    objectClass->get_property = wpeInputMethodContextGetProperty;

    /**
     * WPEInputMethodContext:view:
     *
     * The #WPEView associated with the #WPEInputMethodContext
     */
    sObjProperties[PROP_VIEW] =
        g_param_spec_object(
            "view",
            nullptr, nullptr,
            WPE_TYPE_VIEW,
            static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS | G_PARAM_CONSTRUCT_ONLY));

    /**
     * WPEInputMethodContext:input-purpose:
     *
     * The purpose of the text field that the #WPEInputMethodContext is connected to.
     *
     * This property can be used by on-screen keyboards and other input
     * methods to adjust their behavior.
     */
    sObjProperties[PROP_INPUT_PURPOSE] =
        g_param_spec_enum(
            "input-purpose",
            nullptr, nullptr,
            WPE_TYPE_INPUT_PURPOSE,
            WPE_INPUT_PURPOSE_FREE_FORM,
            static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY));

    /**
     * WPEInputMethodContext:input-hints:
     *
     * Additional hints that allow input methods to fine-tune
     * their behavior.
     */
    sObjProperties[PROP_INPUT_HINTS] =
        g_param_spec_flags(
            "input-hints",
            nullptr, nullptr,
            WPE_TYPE_INPUT_HINTS,
            WPE_INPUT_HINT_NONE,
            static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY));

    /**
     * WPEInputMethodContext:enter-key-hint:
     *
     * The action of the enter key of the text field that the #WPEInputMethodContext
     * is connected to.
     *
     * For example, this property can be used by on-screen keyboards to choose
     * the label of the “Enter” key.
     *
     * Since: 2.56
     */
    sObjProperties[PROP_ENTER_KEY_HINT] =
        g_param_spec_enum(
            "enter-key-hint",
            nullptr, nullptr,
            WPE_TYPE_INPUT_ENTER_KEY_HINT,
            WPE_INPUT_ENTER_KEY_HINT_UNSPECIFIED,
            static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY));

    g_object_class_install_properties(objectClass, N_PROPERTIES, sObjProperties.data());

     /**
     * WPEInputMethodContext::preedit-started:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     *
     * Emitted when a new preediting sequence starts.
     */
    signals[PREEDIT_STARTED] = g_signal_new(
        "preedit-started",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 0);

    /**
     * WPEInputMethodContext::preedit-changed:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     *
     * Emitted whenever the preedit sequence currently being entered has changed.
     * It is also emitted at the end of a preedit sequence, in which case
     * wpe_input_method_context_get_preedit_string() returns the empty string.
     */
    signals[PREEDIT_CHANGED] = g_signal_new(
        "preedit-changed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 0);

    /**
     * WPEInputMethodContext::preedit-finished:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     *
     * Emitted when a preediting sequence has been completed or canceled.
     */
    signals[PREEDIT_FINISHED] = g_signal_new(
        "preedit-finished",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 0);

    /**
     * WPEInputMethodContext::committed:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     * @text: the string result
     *
     * Emitted when a complete input sequence has been entered by the user.
     * This can be a single character immediately after a key press or the
     * final result of preediting.
     */
    signals[COMMITTED] = g_signal_new(
        "committed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 1,
        G_TYPE_STRING);

    /**
     * WPEInputMethodContext::delete-surrounding:
     * @context: the #WPEInputMethodContext on which the signal is emitted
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
     * Note that the indexes passed to wpe_input_method_context_set_surrounding() are in bytes instead.
     * An input method that counts in Unicode code points or in bytes should emit
     * #WPEInputMethodContext::delete-surrounding-code-points or
     * #WPEInputMethodContext::delete-surrounding-bytes instead.
     */
    signals[DELETE_SURROUNDING] = g_signal_new(
        "delete-surrounding",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_UINT);

    /**
     * WPEInputMethodContext::set-selection:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     * @start: the offset of the start of the new selection from the start of the current one, in UTF-16 code units
     * @end: the offset of the end of the new selection from the start of the current one, in UTF-16 code units
     *
     * Emitted when the input method wants to move the cursor or to select text.
     * Both @start and @end are counted from the start of the current selection, or from
     * the cursor if there is no selection, like the offset of #WPEInputMethodContext::delete-surrounding:
     * a negative value means a position before it. If @start and @end are equal the
     * cursor is moved there and nothing is selected. If @end is before @start, the text
     * between them is selected just the same.
     *
     * If there is a preedit string, it is removed first and the offsets are counted
     * from the position where it started; the input method has to emit
     * #WPEInputMethodContext::preedit-changed again to keep it.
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
     * Note that the indexes passed to wpe_input_method_context_set_surrounding() are in bytes instead.
     * An input method that counts in Unicode code points or in bytes should emit
     * #WPEInputMethodContext::set-selection-code-points or
     * #WPEInputMethodContext::set-selection-bytes instead.
     *
     * Since: 2.56
     */
    signals[SET_SELECTION] = g_signal_new(
        "set-selection",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_INT);

    /**
     * WPEInputMethodContext::request-surrounding:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     * @task: the #GTask of the request
     *
     * Emitted by wpe_input_method_context_request_surrounding() to ask the web view for
     * the text surrounding the cursor.
     *
     * This signal is handled by the web view that uses @context. The handler ends @task,
     * at once or later, with g_task_return_pointer() and a #GVariant of type `(suu)`,
     * not floating (see g_variant_ref_sink()), that holds the text, the byte index of the
     * insertion cursor and the byte index of the selection cursor, or with an error.
     *
     * Since: 2.56
     */
    signals[REQUEST_SURROUNDING] = g_signal_new(
        "request-surrounding",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 1,
        G_TYPE_TASK);

    /**
     * WPEInputMethodContext::delete-surrounding-code-points:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     * @offset: the offset of the text to be deleted from the start of the selection, in Unicode code points
     * @n_code_points: the number of Unicode code points to be deleted
     *
     * Emitted when the input method wants to delete the context surrounding the cursor.
     * This is the same as #WPEInputMethodContext::delete-surrounding, but @offset and
     * @n_code_points are counted in Unicode code points: a character outside the
     * Basic Multilingual Plane, like most emoji, counts as 1.
     *
     * The values are converted when the deletion is made, using the text the page has
     * then, so they stay right when the text passed to
     * wpe_input_method_context_set_surrounding() is not up to date.
     *
     * Since: 2.56
     */
    signals[DELETE_SURROUNDING_CODE_POINTS] = g_signal_new(
        "delete-surrounding-code-points",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_UINT);

    /**
     * WPEInputMethodContext::delete-surrounding-bytes:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     * @offset: the offset of the text to be deleted from the start of the selection, in bytes of UTF-8
     * @n_bytes: the number of bytes of UTF-8 to be deleted
     *
     * Emitted when the input method wants to delete the context surrounding the cursor.
     * This is the same as #WPEInputMethodContext::delete-surrounding, but @offset and
     * @n_bytes are counted in bytes of the text encoded as UTF-8, like the indexes passed to
     * wpe_input_method_context_set_surrounding() and the lengths of the Wayland
     * text input protocols.
     *
     * The values are converted when the deletion is made, using the text the page has
     * then, so they stay right when the text passed to
     * wpe_input_method_context_set_surrounding() is not up to date.
     * If the text to be deleted starts or ends inside a character, the whole character is deleted.
     *
     * Since: 2.56
     */
    signals[DELETE_SURROUNDING_BYTES] = g_signal_new(
        "delete-surrounding-bytes",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_UINT);

    /**
     * WPEInputMethodContext::set-selection-code-points:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     * @start: the offset of the start of the new selection from the start of the current one, in Unicode code points
     * @end: the offset of the end of the new selection from the start of the current one, in Unicode code points
     *
     * Emitted when the input method wants to move the cursor or to select text.
     * This is the same as #WPEInputMethodContext::set-selection, but @start and @end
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
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_INT);

    /**
     * WPEInputMethodContext::set-selection-bytes:
     * @context: the #WPEInputMethodContext on which the signal is emitted
     * @start: the offset of the start of the new selection from the start of the current one, in bytes of UTF-8
     * @end: the offset of the end of the new selection from the start of the current one, in bytes of UTF-8
     *
     * Emitted when the input method wants to move the cursor or to select text.
     * This is the same as #WPEInputMethodContext::set-selection, but @start and @end
     * are counted in bytes of the text encoded as UTF-8, like the indexes passed to
     * wpe_input_method_context_set_surrounding().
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
        0, nullptr, nullptr,
        g_cclosure_marshal_generic,
        G_TYPE_NONE, 2,
        G_TYPE_INT,
        G_TYPE_INT);
}

/**
 * wpe_input_method_context_new:
 * @view: a #WPEView
 *
 * Create a new #WPEInputMethodContext for @view
 *
 * Returns: (transfer full): a #WPEInputMethodContext
 */
WPEInputMethodContext* wpe_input_method_context_new(WPEView* view)
{
    g_return_val_if_fail(WPE_IS_VIEW(view), nullptr);

    return wpeDisplayCreateInputMethodContext(wpe_view_get_display(view), view);
}

/**
 * wpe_input_method_context_get_view:
 * @context: a #WPEInputMethodContext
 *
 * Get the #WPEView of @context
 *
 * Returns: (transfer none) (nullable): a #WPEView
 */

WPEView* wpe_input_method_context_get_view(WPEInputMethodContext   *context)
{
    g_return_val_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context), nullptr);

    return context->priv->view.get();
}

/**
 * wpe_input_method_context_get_display:
 * @context: a #WPEInputMethodContext
 *
 * Get the #WPEDisplay of @context
 *
 * Returns: (transfer none): a #WPEDisplay
 */
WPEDisplay* wpe_input_method_context_get_display(WPEInputMethodContext* context)
{
    g_return_val_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context), nullptr);

    return context->priv->view ? wpe_view_get_display(context->priv->view.get()) : nullptr;
}

/**
 * wpe_input_method_context_get_input_purpose:
 * @context: a #WPEInputMethodContext
 *
 * Get the purpose of the text field that @context is connected to.
 *
 * Returns: a #WPEInputPurpose
 */
WPEInputPurpose wpe_input_method_context_get_input_purpose(WPEInputMethodContext* context)
{
    g_return_val_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context), WPE_INPUT_PURPOSE_FREE_FORM);

    return context->priv->purpose;
}

/**
 * wpe_input_method_context_set_input_purpose:
 * @context: a #WPEInputMethodContext
 * @purpose: a #WPEInputPurpose
 *
 * Set the purpose of the text field that @context is connected to.
 */
void wpe_input_method_context_set_input_purpose(WPEInputMethodContext* context, WPEInputPurpose purpose)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    if (context->priv->purpose == purpose)
        return;

    context->priv->purpose = purpose;
    g_object_notify_by_pspec(G_OBJECT(context), sObjProperties[PROP_INPUT_PURPOSE]);
}

/**
 * wpe_input_method_context_get_input_hints:
 * @context: a #WPEInputMethodContext
 *
 * Get hints of @context that allow input methods to fine-tune their behavior.
 *
 * Returns: a #WPEInputHints
 */
WPEInputHints wpe_input_method_context_get_input_hints(WPEInputMethodContext* context)
{
    g_return_val_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context), WPE_INPUT_HINT_NONE);

    return context->priv->hints;
}

/**
 * wpe_input_method_context_set_input_hints:
 * @context: a #WPEInputMethodContext
 * @hints: a #WPEInputHints
 *
 * Set hints of @context that allow input methods to fine-tune their behavior.
 */
void wpe_input_method_context_set_input_hints(WPEInputMethodContext* context, WPEInputHints hints)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    if (context->priv->hints == hints)
        return;

    context->priv->hints = hints;
    g_object_notify_by_pspec(G_OBJECT(context), sObjProperties[PROP_INPUT_HINTS]);
}

/**
 * wpe_input_method_context_get_enter_key_hint:
 * @context: a #WPEInputMethodContext
 *
 * Get the action of the enter key of the text field that @context is connected to.
 *
 * Returns: a #WPEInputEnterKeyHint
 *
 * Since: 2.56
 */
WPEInputEnterKeyHint wpe_input_method_context_get_enter_key_hint(WPEInputMethodContext* context)
{
    g_return_val_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context), WPE_INPUT_ENTER_KEY_HINT_UNSPECIFIED);

    return context->priv->enterKeyHint;
}

/**
 * wpe_input_method_context_set_enter_key_hint:
 * @context: a #WPEInputMethodContext
 * @hint: a #WPEInputEnterKeyHint
 *
 * Set the action of the enter key of the text field that @context is connected to.
 *
 * Since: 2.56
 */
void wpe_input_method_context_set_enter_key_hint(WPEInputMethodContext* context, WPEInputEnterKeyHint hint)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    if (context->priv->enterKeyHint == hint)
        return;

    context->priv->enterKeyHint = hint;
    g_object_notify_by_pspec(G_OBJECT(context), sObjProperties[PROP_ENTER_KEY_HINT]);
}

/**
 * wpe_input_method_context_get_preedit_string:
 * @context: a #WPEInputMethodContext
 * @text: (out) (transfer full) (nullable): location to store the preedit string
 * @underlines: (out) (transfer full) (nullable) (element-type WPEInputMethodUnderline): location to store the underlines as a #GList of #WPEInputMethodUnderline
 * @cursor_offset: (out) (nullable): location to store the position of cursor in preedit string, in Unicode code points
 *
 * Get the pre-edit string and a list of WPEInputMethodUnderline.
 *
 * Get the current pre-edit string for the @context, and a list of WPEInputMethodUnderline to apply to the string.
 * The string will be displayed inserted at @cursor_offset.
 */
void wpe_input_method_context_get_preedit_string(WPEInputMethodContext* context, char **text, GList** underlines, guint* cursorOffset)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    auto* imeClass = WPE_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imeClass->get_preedit_string)
        imeClass->get_preedit_string(context, text, underlines, cursorOffset);
}

/**
 * wpe_input_method_context_filter_key_event:
 * @context: a #WPEInputMethodContext
 * @event: the key event
 *
 * Allow an input method to internally handle key press and release
 * events. If this function returns %TRUE, then no further processing
 * should be done for this key event.
 *
 * Returns: %TRUE if the input method handled the key event.
 **/
gboolean wpe_input_method_context_filter_key_event(WPEInputMethodContext* context, WPEEvent* event)
{
    g_return_val_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context), false);

    auto* imeClass = WPE_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imeClass->filter_key_event)
        return imeClass->filter_key_event(context, event);
    return FALSE;
}

/**
 * wpe_input_method_context_focus_in:
 * @context: a #WPEInputMethodContext
 *
 * Notify @context that the associated input has gained focus.
 */
void wpe_input_method_context_focus_in(WPEInputMethodContext* context)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    auto* imeClass = WPE_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imeClass->focus_in)
        imeClass->focus_in(context);
}

/**
 * wpe_input_method_context_focus_out:
 * @context: a #WPEInputMethodContext
 *
 * Notify @context that the associated input has lost focus.
 */
void wpe_input_method_context_focus_out(WPEInputMethodContext* context)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    auto* imeClass = WPE_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imeClass->focus_out)
        imeClass->focus_out(context);
}

/**
 * wpe_input_method_context_set_cursor_area:
 * @context: a #WPEInputMethodContext
 * @x: the x coordinate of cursor location
 * @y: the y coordinate of cursor location
 * @width: the width of cursor area
 * @height: the height of cursor area
 *
 * Notify @context that the cursor area changed in the associated input.
 */
void wpe_input_method_context_set_cursor_area(WPEInputMethodContext* context, int x, int y, int width, int height)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    auto* imeClass = WPE_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imeClass->set_cursor_area)
        imeClass->set_cursor_area(context, x, y, width, height);
}

/**
 * wpe_input_method_context_set_surrounding:
 * @context: a #WPEInputMethodContext
 * @text: text surrounding the insertion point
 * @length: the length of @text, or -1 if @text is nul-terminated
 * @cursor_index: the byte index of the insertion cursor within @text.
 * @selection_index: the byte index of the selection cursor within @text.
 *
 * Notify @context that the context surrounding the cursor has changed.
 *
 * If there's no selection @selection_index is the same as @cursor_index.
 */
void wpe_input_method_context_set_surrounding(WPEInputMethodContext* context, const char* text, guint length, guint cursorIndex, guint selectionIndex)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    auto* imeClass = WPE_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imeClass->set_surrounding)
        imeClass->set_surrounding(context, text, length, cursorIndex, selectionIndex);
}

/**
 * wpe_input_method_context_request_surrounding:
 * @context: a #WPEInputMethodContext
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
 * from the text passed to wpe_input_method_context_set_surrounding() in the
 * meantime, which assumes that the web page takes every change as it is; a web page
 * can reject or rewrite what the input method does. Changes made after this call may
 * or may not be included in the answer.
 *
 * The request always ends, and @callback is called exactly once: with the surrounding
 * text, or with an error. It fails with %G_IO_ERROR_NOT_FOUND if no editable element
 * has the focus, if the element loses the focus before the answer arrives, or if
 * @context is not used by a web view; with %G_IO_ERROR_FAILED if the web process
 * exits before answering; and with %G_IO_ERROR_CANCELLED if @cancellable is cancelled.
 *
 * When the request ends, @callback is called. You can then call
 * wpe_input_method_context_request_surrounding_finish() to get the result.
 *
 * Since: 2.56
 */
void wpe_input_method_context_request_surrounding(WPEInputMethodContext* context, GCancellable* cancellable, GAsyncReadyCallback callback, gpointer userData)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    GRefPtr<GTask> task = adoptGRef(g_task_new(context, cancellable, callback, userData));
    if (!g_signal_has_handler_pending(context, signals[REQUEST_SURROUNDING], 0, TRUE)) {
        g_task_return_new_error(task.get(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "The input method context is not used by a web view");
        return;
    }

    g_signal_emit(context, signals[REQUEST_SURROUNDING], 0, task.get());
}

/**
 * wpe_input_method_context_request_surrounding_finish:
 * @context: a #WPEInputMethodContext
 * @result: a #GAsyncResult
 * @text: (out) (transfer full): location to store the text surrounding the insertion point
 * @cursor_index: (out) (optional): location to store the byte index of the insertion cursor within @text
 * @selection_index: (out) (optional): location to store the byte index of the selection cursor within @text
 * @error: return location for error or %NULL to ignore
 *
 * Finish an asynchronous operation started with wpe_input_method_context_request_surrounding().
 *
 * The values are the ones wpe_input_method_context_set_surrounding() passes:
 * @text doesn't include the preedit string, and if there's no selection
 * @selection_index is the same as @cursor_index.
 *
 * Returns: %TRUE if the surrounding text was returned, or %FALSE in case of error.
 *
 * Since: 2.56
 */
gboolean wpe_input_method_context_request_surrounding_finish(WPEInputMethodContext* context, GAsyncResult* result, char** text, guint* cursorIndex, guint* selectionIndex, GError** error)
{
    g_return_val_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context), FALSE);
    g_return_val_if_fail(g_task_is_valid(result, context), FALSE);
    g_return_val_if_fail(text, FALSE);

    GRefPtr<GVariant> surrounding = adoptGRef(static_cast<GVariant*>(g_task_propagate_pointer(G_TASK(result), error)));
    if (!surrounding)
        return FALSE;

    g_return_val_if_fail(g_variant_is_of_type(surrounding.get(), G_VARIANT_TYPE("(suu)")), FALSE);
    guint cursor, selection;
    g_variant_get(surrounding.get(), "(suu)", text, &cursor, &selection);
    if (cursorIndex)
        *cursorIndex = cursor;
    if (selectionIndex)
        *selectionIndex = selection;
    return TRUE;
}

/**
 * wpe_input_method_context_reset:
 * @context: a #WPEInputMethodContext
 *
 * Reset the @context.
 *
 * This ends any composition in progress: the input method drops its preedit. The context may do
 * this without emitting #WPEInputMethodContext::preedit-changed or the other preedit signals, so the
 * caller should drop its own copy of the preedit. Where the protocol's reset doesn't make the input
 * method drop its preedit, as with text-input-v3, the context moves the input focus out and back
 * in while a preedit is shown.
 */
void wpe_input_method_context_reset(WPEInputMethodContext* context)
{
    g_return_if_fail(WPE_IS_INPUT_METHOD_CONTEXT(context));

    auto* imeClass = WPE_INPUT_METHOD_CONTEXT_GET_CLASS(context);
    if (imeClass->reset)
        imeClass->reset(context);
}
