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
#include "WebKitInputMethodContextImplGtk.h"

#include <gtk/gtk.h>
#include <wtf/MathExtras.h>
#include <wtf/MonotonicTime.h>
#include <wtf/SetForScope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/glib/WTFGType.h>
#include <wtf/text/CString.h>
#include <wtf/text/StringCommon.h>

#if USE(GTK4) && !GTK_CHECK_VERSION(4, 14, 0)
#include <dlfcn.h>
#endif

struct _WebKitInputMethodContextImplGtkPrivate {
    GRefPtr<GtkIMContext> context;
    UTF8CString surroundingText;
    unsigned surroundingCursorIndex;
    bool hasFocus;
    bool isCyclingFocus;
    // After a reset drops a preedit, the input method may commit it (GNOME Shell does when the text input is disabled),
    // and that text belongs to the composition the reset ended.
    MonotonicTime ignoreCommitsUntil;
};

WEBKIT_DEFINE_TYPE(WebKitInputMethodContextImplGtk, webkit_input_method_context_impl_gtk, WEBKIT_TYPE_INPUT_METHOD_CONTEXT)

static GtkInputPurpose toGtkInputPurpose(WebKitInputPurpose purpose)
{
    switch (purpose) {
    case WEBKIT_INPUT_PURPOSE_FREE_FORM:
    case WEBKIT_INPUT_PURPOSE_SEARCH:
        return GTK_INPUT_PURPOSE_FREE_FORM;
    case WEBKIT_INPUT_PURPOSE_DIGITS:
        return GTK_INPUT_PURPOSE_DIGITS;
    case WEBKIT_INPUT_PURPOSE_NUMBER:
        return GTK_INPUT_PURPOSE_NUMBER;
    case WEBKIT_INPUT_PURPOSE_PHONE:
        return GTK_INPUT_PURPOSE_PHONE;
    case WEBKIT_INPUT_PURPOSE_URL:
        return GTK_INPUT_PURPOSE_URL;
    case WEBKIT_INPUT_PURPOSE_EMAIL:
        return GTK_INPUT_PURPOSE_EMAIL;
    case WEBKIT_INPUT_PURPOSE_PASSWORD:
        return GTK_INPUT_PURPOSE_PASSWORD;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

static GtkInputHints toGtkInputHints(WebKitInputHints hints)
{
    unsigned gtkHints = 0;
    if (hints & WEBKIT_INPUT_HINT_SPELLCHECK)
        gtkHints |= GTK_INPUT_HINT_SPELLCHECK;
    else
        gtkHints |= GTK_INPUT_HINT_NO_SPELLCHECK;
    if (hints & WEBKIT_INPUT_HINT_LOWERCASE)
        gtkHints |= GTK_INPUT_HINT_LOWERCASE;
    if (hints & WEBKIT_INPUT_HINT_UPPERCASE_CHARS)
        gtkHints |= GTK_INPUT_HINT_UPPERCASE_CHARS;
    if (hints & WEBKIT_INPUT_HINT_UPPERCASE_WORDS)
        gtkHints |= GTK_INPUT_HINT_UPPERCASE_WORDS;
    if (hints & WEBKIT_INPUT_HINT_UPPERCASE_SENTENCES)
        gtkHints |= GTK_INPUT_HINT_UPPERCASE_SENTENCES;
    if (hints & WEBKIT_INPUT_HINT_INHIBIT_OSK)
        gtkHints |= GTK_INPUT_HINT_INHIBIT_OSK;
#if USE(GTK4)
    if (hints & WEBKIT_INPUT_HINT_PRIVATE)
        gtkHints |= GTK_INPUT_HINT_PRIVATE;
#endif
    return static_cast<GtkInputHints>(gtkHints);
}

static void inputPurposeChangedCallback(WebKitInputMethodContextImplGtk* context)
{
    g_object_set(context->priv->context.get(), "input-purpose", toGtkInputPurpose(webkit_input_method_context_get_input_purpose(WEBKIT_INPUT_METHOD_CONTEXT(context))), nullptr);
}

static void inputHintsChangedCallback(WebKitInputMethodContextImplGtk* context)
{
    g_object_set(context->priv->context.get(), "input-hints", toGtkInputHints(webkit_input_method_context_get_input_hints(WEBKIT_INPUT_METHOD_CONTEXT(context))), nullptr);
}

static void contextPreeditStartCallback(WebKitInputMethodContextImplGtk* context)
{
    if (context->priv->isCyclingFocus)
        return;
    g_signal_emit_by_name(context, "preedit-started", nullptr);
}

static void contextPreeditChangedCallback(WebKitInputMethodContextImplGtk* context)
{
    if (context->priv->isCyclingFocus)
        return;
    g_signal_emit_by_name(context, "preedit-changed", nullptr);
}

static void contextPreeditEndCallback(WebKitInputMethodContextImplGtk* context)
{
    if (context->priv->isCyclingFocus)
        return;
    g_signal_emit_by_name(context, "preedit-finished", nullptr);
}

static void contextCommitCallback(WebKitInputMethodContextImplGtk* context, const char* text)
{
    if (context->priv->isCyclingFocus || MonotonicTime::now() < context->priv->ignoreCommitsUntil)
        return;
    g_signal_emit_by_name(context, "committed", text, nullptr);
}

static gboolean contextRetrieveSurrounding(WebKitInputMethodContextImplGtk* context)
{
    auto* priv = context->priv;
    auto surroundingTextCharacters = byteCast<char>(priv->surroundingText.span());
    gtk_im_context_set_surrounding(priv->context.get(), surroundingTextCharacters.data(), surroundingTextCharacters.size(), priv->surroundingCursorIndex);
    return TRUE;
}

static gboolean contextDeleteSurrounding(WebKitInputMethodContextImplGtk* context, int offset, int characterCount)
{
    if (characterCount < 0)
        return FALSE;

    // GtkIMContext counts in characters (code points).
    g_signal_emit_by_name(context, "delete-surrounding-code-points", offset, static_cast<unsigned>(characterCount), nullptr);
    return TRUE;
}

static void webkitInputMethodContextImplGtkConstructed(GObject* object)
{
    G_OBJECT_CLASS(webkit_input_method_context_impl_gtk_parent_class)->constructed(object);

    g_signal_connect_swapped(object, "notify::input-purpose", G_CALLBACK(inputPurposeChangedCallback), object);
    g_signal_connect_swapped(object, "notify::input-hints", G_CALLBACK(inputHintsChangedCallback), object);

    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(object)->priv;
    priv->context = adoptGRef(gtk_im_multicontext_new());
    g_signal_connect_object(priv->context.get(), "preedit-start", G_CALLBACK(contextPreeditStartCallback), object, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->context.get(), "preedit-changed", G_CALLBACK(contextPreeditChangedCallback), object, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->context.get(), "preedit-end", G_CALLBACK(contextPreeditEndCallback), object, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->context.get(), "commit", G_CALLBACK(contextCommitCallback), object, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->context.get(), "retrieve-surrounding", G_CALLBACK(contextRetrieveSurrounding), object, G_CONNECT_SWAPPED);
    g_signal_connect_object(priv->context.get(), "delete-surrounding", G_CALLBACK(contextDeleteSurrounding), object, G_CONNECT_SWAPPED);

    // Push the current hints so that the platform context starts with spell checking off.
    inputHintsChangedCallback(WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(object));
}

static void webkitInputMethodContextImplGtkSetEnablePreedit(WebKitInputMethodContext* context, gboolean enabled)
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    gtk_im_context_set_use_preedit(priv->context.get(), enabled);
}

enum class PreeditOffsetRounding : bool { Back, Forward };

// Converts a byte offset in the pre-edit to code points. An offset past the end is the end. An offset inside a
// character follows the rule for edits: a range grows to whole characters, so its start moves back, and its end
// moves forward.
static unsigned preeditCharacterOffset(std::span<const char> text, int byteOffset, PreeditOffsetRounding rounding)
{
    auto clampedByteOffset = std::min<size_t>(clampTo<unsigned>(byteOffset), text.size());
    // A character the offset is inside of is counted.
    auto offset = g_utf8_pointer_to_offset(text.data(), text.subspan(clampedByteOffset).data());
    bool insideCharacter = clampedByteOffset < text.size() && (static_cast<unsigned char>(text[clampedByteOffset]) & 0xC0) == 0x80;
    if (rounding == PreeditOffsetRounding::Back && insideCharacter)
        offset--;
    return offset;
}

static void webkitInputMethodContextImplGtkGetPreedit(WebKitInputMethodContext* context, char** text, GList** underlines, guint* cursorOffset)
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    GUniqueOutPtr<char> preeditText;
    PangoAttrList* attrList = nullptr;
    int offset;
    gtk_im_context_get_preedit_string(priv->context.get(), (text || underlines) ? &preeditText.outPtr() : nullptr, underlines ? &attrList : nullptr, &offset);

    if (underlines) {
        *underlines = nullptr;
        if (attrList) {
            // Pango ranges are in bytes; WebKitInputMethodContext gives underlines in code points.
            auto preeditSpan = unsafeSpan(preeditText.get() ? preeditText.get() : "");
            PangoAttrIterator* iter = pango_attr_list_get_iterator(attrList);

            do {
                if (!pango_attr_iterator_get(iter, PANGO_ATTR_UNDERLINE))
                    continue;

                int start, end;
                pango_attr_iterator_range(iter, &start, &end);

                auto* underline = webkit_input_method_underline_new(preeditCharacterOffset(preeditSpan, start, PreeditOffsetRounding::Back),
                    preeditCharacterOffset(preeditSpan, end, PreeditOffsetRounding::Forward));
                if (auto* colorAttribute = pango_attr_iterator_get(iter, PANGO_ATTR_UNDERLINE_COLOR)) {
                    PangoColor* color = &(reinterpret_cast<PangoAttrColor*>(colorAttribute))->color;
                    GdkRGBA rgba = { color->red / 65535.f, color->green / 65535.f, color->blue / 65535.f, 1.f };
                    webkit_input_method_underline_set_color(underline, &rgba);
                }

                *underlines = g_list_prepend(*underlines, underline);
            } while (pango_attr_iterator_next(iter));
            pango_attr_iterator_destroy(iter);
        }
    }

    g_clear_pointer(&attrList, pango_attr_list_unref);

    if (text)
        *text = preeditText.release();

    if (cursorOffset)
        *cursorOffset = clampTo<unsigned>(offset);
}

#if USE(GTK4)
static gboolean webkitInputMethodContextImplGtkFilterKeyEvent(WebKitInputMethodContext* context, GdkEvent* keyEvent)
#else
static gboolean webkitInputMethodContextImplGtkFilterKeyEvent(WebKitInputMethodContext* context, GdkEventKey* keyEvent)
#endif
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    priv->ignoreCommitsUntil = { };
    return gtk_im_context_filter_keypress(priv->context.get(), keyEvent);
}

static void webkitInputMethodContextImplGtkNotifyFocusIn(WebKitInputMethodContext* context)
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    priv->hasFocus = true;
    gtk_im_context_focus_in(priv->context.get());

#if USE(GTK4)
    // Since GTK 4.14 the input method context no longer asks for the on-screen keyboard by itself.
    // Ask for it when an editable element gets the focus, like the input method contexts of the WPE
    // Platform do, unless a script focused it without user interaction. The compositor decides
    // whether to show it.
    if (!(webkit_input_method_context_get_input_hints(context) & WEBKIT_INPUT_HINT_INHIBIT_OSK)) {
#if GTK_CHECK_VERSION(4, 14, 0)
        gtk_im_context_activate_osk(priv->context.get(), nullptr);
#else
        // GTK has a backwards-compatible ABI, so it is possible to build against versions older
        // than 4.14 and then use a newer version at runtime. Use gtk_im_context_activate_osk()
        // if available at runtime.
        static gboolean (*gtkIMContextActivateOSK)(GtkIMContext*, GdkEvent*) =
            reinterpret_cast<decltype(gtkIMContextActivateOSK)>(dlsym(RTLD_DEFAULT, "gtk_im_context_activate_osk"));
        if (gtkIMContextActivateOSK)
            gtkIMContextActivateOSK(priv->context.get(), nullptr);
#endif // GTK_CHECK_VERSION(4, 14, 0)
    }
#endif // USE(GTK4)
}

static void webkitInputMethodContextImplGtkNotifyFocusOut(WebKitInputMethodContext* context)
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    priv->hasFocus = false;
    gtk_im_context_focus_out(priv->context.get());
}

static void webkitInputMethodContextImplGtkNotifyCursorArea(WebKitInputMethodContext* context, int x, int y, int width, int height)
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    GdkRectangle cursorRect = { x, y, width, height };
    gtk_im_context_set_cursor_location(priv->context.get(), &cursorRect);
}

static void webkitInputMethodContextImplGtkNotifySurrounding(WebKitInputMethodContext* context, const gchar* text, unsigned length, unsigned cursorIndex, unsigned)
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    priv->surroundingText = UTF8CString::fromUTF8(unsafeMakeSpan(text, length));
    priv->surroundingCursorIndex = cursorIndex;
}

static void webkitInputMethodContextImplGtkReset(WebKitInputMethodContext* context)
{
    auto* priv = WEBKIT_INPUT_METHOD_CONTEXT_IMPL_GTK(context)->priv;
    gtk_im_context_reset(priv->context.get());
    if (!priv->hasFocus)
        return;

    // With GTK 4 on Wayland a reset only sends the state again, and the input method keeps its preedit. Moving the
    // focus out and back in makes it drop the preedit. The caller has already dropped its own, so what the input
    // method context emits meanwhile is not forwarded. Don't ask for the onscreen keyboard again.
    GUniqueOutPtr<char> preedit;
    gtk_im_context_get_preedit_string(priv->context.get(), &preedit.outPtr(), nullptr, nullptr);
    if (!preedit || !*preedit.get())
        return;

    SetForScope isCyclingFocus(priv->isCyclingFocus, true);
    priv->ignoreCommitsUntil = MonotonicTime::now() + 100_ms;
    gtk_im_context_focus_out(priv->context.get());
    gtk_im_context_focus_in(priv->context.get());
}

static void webkit_input_method_context_impl_gtk_class_init(WebKitInputMethodContextImplGtkClass* klass)
{
    GObjectClass* objectClass = G_OBJECT_CLASS(klass);
    objectClass->constructed = webkitInputMethodContextImplGtkConstructed;

    auto* imClass = WEBKIT_INPUT_METHOD_CONTEXT_CLASS(klass);
    imClass->set_enable_preedit = webkitInputMethodContextImplGtkSetEnablePreedit;
    imClass->get_preedit = webkitInputMethodContextImplGtkGetPreedit;
    imClass->filter_key_event = webkitInputMethodContextImplGtkFilterKeyEvent;
    imClass->notify_focus_in = webkitInputMethodContextImplGtkNotifyFocusIn;
    imClass->notify_focus_out = webkitInputMethodContextImplGtkNotifyFocusOut;
    imClass->notify_cursor_area = webkitInputMethodContextImplGtkNotifyCursorArea;
    imClass->notify_surrounding = webkitInputMethodContextImplGtkNotifySurrounding;
    imClass->reset = webkitInputMethodContextImplGtkReset;
}

WebKitInputMethodContext* webkitInputMethodContextImplGtkNew()
{
    return WEBKIT_INPUT_METHOD_CONTEXT(g_object_new(WEBKIT_TYPE_INPUT_METHOD_CONTEXT_IMPL_GTK, nullptr));
}

void webkitInputMethodContextImplGtkSetClientWidget(WebKitInputMethodContextImplGtk* context, GtkWidget* widget)
{
#if USE(GTK4)
    gtk_im_context_set_client_widget(context->priv->context.get(), widget);
#else
    gtk_im_context_set_client_window(context->priv->context.get(), widget ? gtk_widget_get_window(widget) : nullptr);
#endif
}
