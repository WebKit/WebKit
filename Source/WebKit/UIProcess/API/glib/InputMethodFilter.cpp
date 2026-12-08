/*
 * Copyright (C) 2012, 2014, 2019 Igalia S.L.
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
#include "InputMethodFilter.h"

#include "EditorState.h"
#include "NativeWebKeyboardEvent.h"
#include "WebKitInputMethodContextPrivate.h"
#include "WebKitWebViewPrivate.h"
#include "WebPageProxy.h"
#include <gio/gio.h>
#include <glib/gi18n-lib.h>
#include <unicode/utf16.h>
#include <wtf/SetForScope.h>
#include <wtf/glib/GMallocString.h>
#include <wtf/text/MakeString.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(GTK)
#include "Display.h"
#endif

namespace WebKit {
using namespace WebCore;

InputMethodFilter::~InputMethodFilter()
{
    setContext(nullptr);
}

void InputMethodFilter::preeditStartedCallback(InputMethodFilter* filter)
{
    filter->preeditStarted();
}

void InputMethodFilter::preeditChangedCallback(InputMethodFilter* filter)
{
    filter->preeditChanged();
}

void InputMethodFilter::preeditFinishedCallback(InputMethodFilter* filter)
{
    filter->preeditFinished();
}

void InputMethodFilter::committedCallback(InputMethodFilter* filter, const char* compositionString)
{
    filter->committed(compositionString);
}

void InputMethodFilter::deleteSurroundingCallback(InputMethodFilter* filter, int offset, unsigned count)
{
    filter->deleteSurrounding(offset, count, InputMethodOffsetUnit::UTF16CodeUnits);
}

void InputMethodFilter::deleteSurroundingCodePointsCallback(InputMethodFilter* filter, int offset, unsigned count)
{
    filter->deleteSurrounding(offset, count, InputMethodOffsetUnit::CodePoints);
}

void InputMethodFilter::deleteSurroundingBytesCallback(InputMethodFilter* filter, int offset, unsigned count)
{
    filter->deleteSurrounding(offset, count, InputMethodOffsetUnit::UTF8Bytes);
}

void InputMethodFilter::setSelectionCallback(InputMethodFilter* filter, int start, int end)
{
    filter->setSelection(start, end, InputMethodOffsetUnit::UTF16CodeUnits);
}

void InputMethodFilter::setSelectionCodePointsCallback(InputMethodFilter* filter, int start, int end)
{
    filter->setSelection(start, end, InputMethodOffsetUnit::CodePoints);
}

void InputMethodFilter::setSelectionBytesCallback(InputMethodFilter* filter, int start, int end)
{
    filter->setSelection(start, end, InputMethodOffsetUnit::UTF8Bytes);
}

void InputMethodFilter::setContext(WebKitInputMethodContext* context)
{
    if (m_context) {
        // Before failing the requests: a callback can ask again, and that has to fail too.
        webkitInputMethodContextSetSurroundingRequestHandler(m_context.get(), nullptr);
        failSurroundingRequests(_("The input method context was removed from the web view"));
        webkitInputMethodContextSetWebView(m_context.get(), nullptr);
        g_signal_handlers_disconnect_matched(m_context.get(), G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, this);
    }

    m_context = context;
    m_cursorRect = { };
    m_editorStateSurrounding = std::nullopt;
    m_lastEditInEditorStateSurrounding = { };
    m_coveringEditorStateSurrounding = std::nullopt;
    m_pendingEdits.clear();
    m_surrounding = { };
    if (!m_context)
        return;

    ASSERT(webkitInputMethodContextGetWebView(m_context.get()));
    g_signal_connect_swapped(m_context.get(), "preedit-started", G_CALLBACK(preeditStartedCallback), this);
    g_signal_connect_swapped(m_context.get(), "preedit-changed", G_CALLBACK(preeditChangedCallback), this);
    g_signal_connect_swapped(m_context.get(), "preedit-finished", G_CALLBACK(preeditFinishedCallback), this);
    g_signal_connect_swapped(m_context.get(), "committed", G_CALLBACK(committedCallback), this);
    g_signal_connect_swapped(m_context.get(), "delete-surrounding", G_CALLBACK(deleteSurroundingCallback), this);
    g_signal_connect_swapped(m_context.get(), "delete-surrounding-code-points", G_CALLBACK(deleteSurroundingCodePointsCallback), this);
    g_signal_connect_swapped(m_context.get(), "delete-surrounding-bytes", G_CALLBACK(deleteSurroundingBytesCallback), this);
    g_signal_connect_swapped(m_context.get(), "set-selection", G_CALLBACK(setSelectionCallback), this);
    g_signal_connect_swapped(m_context.get(), "set-selection-code-points", G_CALLBACK(setSelectionCodePointsCallback), this);
    g_signal_connect_swapped(m_context.get(), "set-selection-bytes", G_CALLBACK(setSelectionBytesCallback), this);
    webkitInputMethodContextSetSurroundingRequestHandler(m_context.get(), [this](GRefPtr<GTask>&& task) {
        requestSurrounding(WTF::move(task));
    });

    notifyContentType();

    if (isEnabled() && isViewFocused())
        notifyFocusedIn();
}

void InputMethodFilter::setState(std::optional<InputMethodState>&& state)
{
    bool focusChanged = state.has_value() != m_state.has_value();
    if (focusChanged && !state) {
        // The input method context already got a focus out when the view lost the focus,
        // or it never got a focus in.
        if (isViewFocused())
            notifyFocusedOut();
        else
            resetForFocusOut();
    }

    m_state = WTF::move(state);
    // After the state changed: a callback can ask again, and that has to fail too.
    if (focusChanged && !m_state)
        failSurroundingRequests(_("The editable element lost the focus"));
    notifyContentType();

    // When a field gets the focus, the last editor state is already the field's: the first to compare edits with.
    if (focusChanged && isEnabled() && m_context) {
        const auto& editorState = page().editorState();
        if (editorState.hasPostLayoutAndVisualData() && page().editorStateIncludesAllInputMethodEdits()) {
            m_coveringEditorStateSurrounding = editorStateSurrounding(editorState);
            m_coveringEditorStateClipping = editorStateSurroundingClipping(editorState);
        }
    }

    if (focusChanged && isEnabled() && isViewFocused())
        notifyFocusedIn();
}

InputMethodFilter::FilterResult InputMethodFilter::filterKeyEvent(PlatformEventKey* keyEvent)
{
    m_keyPressPassedThrough = false;
    if (!isEnabled() || !m_context)
        return { };

    SetForScope filteringContextIsAcive(m_filteringContext.isActive, true);
    m_filteringContext.preeditChanged = false;
    m_compositionResult = { };

#if PLATFORM(WPE) || USE(GTK4)
    bool handled = webkit_input_method_context_filter_key_event(m_context.get(), keyEvent);
#else
    bool handled = webkit_input_method_context_filter_key_event(m_context.get(), reinterpret_cast<GdkEventKey*>(keyEvent));
#endif
    if (!handled) {
        m_keyPressPassedThrough = platformEventKeyIsKeyPress(keyEvent);
        return { };
    }

    // Simple input methods work such that even normal keystrokes fire the commit signal without any preedit change.
    if (!m_filteringContext.preeditChanged && m_compositionResult.length() == 1) {
        m_keyPressPassedThrough = platformEventKeyIsKeyPress(keyEvent);
        return { false, WTF::move(m_compositionResult) };
    }

    if (!platformEventKeyIsKeyPress(keyEvent))
        return { };

    return { true, { } };
}

// The text a key press inserts unless the page stops it, or a null string when that can't be told here.
static String textInsertedByKeyPress(const NativeWebKeyboardEvent& event)
{
    if (event.controlKey() || event.altKey() || event.metaKey())
        return { };
#if PLATFORM(GTK)
    if (!event.commands().isEmpty())
        return { };
#endif
    const auto& text = event.text();
    if (text.isEmpty())
        return { };
    for (auto character : StringView(text).codeUnits()) {
        if (character < 0x20 || character == 0x7f)
            return { };
    }
    return text;
}

// Modifier keys, by their key value (UI Events KeyboardEvent key values, modifier keys): pressing one changes nothing in
// the field.
static bool isModifierKey(const NativeWebKeyboardEvent& event)
{
    static constexpr std::array modifierKeys { "Alt"_s, "AltGraph"_s, "CapsLock"_s, "Control"_s, "Fn"_s, "FnLock"_s, "Hyper"_s,
        "Meta"_s, "NumLock"_s, "ScrollLock"_s, "Shift"_s, "Super"_s, "Symbol"_s, "SymbolLock"_s };
    return std::ranges::find(modifierKeys, event.key()) != modifierKeys.end();
}

// Sends a key event that filterKeyEvent() didn't handle. A key press the input method let through goes in the same
// sequence as the input method's own edits, so that an editor state can say whether it includes it.
void InputMethodFilter::sendKeyEvent(WebPageProxy& page, Ref<NativeWebKeyboardEvent>&& event)
{
    if (!std::exchange(m_keyPressPassedThrough, false)) {
        page.handleKeyboardEvent(WTF::move(event));
        return;
    }

    event->setPassedThroughInputMethod();
    // A modifier key is numbered like the other keys, but there is nothing to replay: the edits after it can be.
    bool isModifier = isModifierKey(event);
    auto text = textInsertedByKeyPress(event);
    auto lastEditID = page.lastInputMethodEditID();
    page.handleKeyboardEvent(WTF::move(event));
    if (isModifier)
        return;
    inputMethodEditWasMade(lastEditID, { text.isNull() ? PendingEdit::Type::Key : PendingEdit::Type::Commit, WTF::move(text) });
}

bool InputMethodFilter::isViewFocused() const
{
    if (!isEnabled() || !m_context)
        return false;

#if ENABLE(DEVELOPER_MODE) && PLATFORM(GTK)
    // Xvfb doesn't support toplevel focus, so the WebView is never focused. We simply assume the WebView is focused
    // since it's the only application running.
    if (Display::singleton().isX11()) {
        if (!g_strcmp0(g_getenv("UNDER_XVFB"), "yes"))
            return true;
    }
#endif

    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    return webkitWebViewGetPage(webView).isViewFocused();
}

static WebKitInputPurpose toWebKitPurpose(InputMethodState::Purpose purpose)
{
    switch (purpose) {
    case InputMethodState::Purpose::FreeForm:
        return WEBKIT_INPUT_PURPOSE_FREE_FORM;
    case InputMethodState::Purpose::Digits:
        return WEBKIT_INPUT_PURPOSE_DIGITS;
    case InputMethodState::Purpose::Number:
        return WEBKIT_INPUT_PURPOSE_NUMBER;
    case InputMethodState::Purpose::Phone:
        return WEBKIT_INPUT_PURPOSE_PHONE;
    case InputMethodState::Purpose::Url:
        return WEBKIT_INPUT_PURPOSE_URL;
    case InputMethodState::Purpose::Email:
        return WEBKIT_INPUT_PURPOSE_EMAIL;
    case InputMethodState::Purpose::Password:
        return WEBKIT_INPUT_PURPOSE_PASSWORD;
    case InputMethodState::Purpose::Search:
        return WEBKIT_INPUT_PURPOSE_SEARCH;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

static WebKitInputEnterKeyHint toWebKitEnterKeyHint(WebCore::EnterKeyHint hint)
{
    switch (hint) {
    case WebCore::EnterKeyHint::Unspecified:
        return WEBKIT_INPUT_ENTER_KEY_HINT_UNSPECIFIED;
    case WebCore::EnterKeyHint::Enter:
        return WEBKIT_INPUT_ENTER_KEY_HINT_ENTER;
    case WebCore::EnterKeyHint::Done:
        return WEBKIT_INPUT_ENTER_KEY_HINT_DONE;
    case WebCore::EnterKeyHint::Go:
        return WEBKIT_INPUT_ENTER_KEY_HINT_GO;
    case WebCore::EnterKeyHint::Next:
        return WEBKIT_INPUT_ENTER_KEY_HINT_NEXT;
    case WebCore::EnterKeyHint::Previous:
        return WEBKIT_INPUT_ENTER_KEY_HINT_PREVIOUS;
    case WebCore::EnterKeyHint::Search:
        return WEBKIT_INPUT_ENTER_KEY_HINT_SEARCH;
    case WebCore::EnterKeyHint::Send:
        return WEBKIT_INPUT_ENTER_KEY_HINT_SEND;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

static WebKitInputHints toWebKitHints(const OptionSet<InputMethodState::Hint>& hints)
{
    unsigned wkHints = 0;
    if (hints.contains(InputMethodState::Hint::Spellcheck))
        wkHints |= WEBKIT_INPUT_HINT_SPELLCHECK;
    if (hints.contains(InputMethodState::Hint::Lowercase))
        wkHints |= WEBKIT_INPUT_HINT_LOWERCASE;
    if (hints.contains(InputMethodState::Hint::UppercaseChars))
        wkHints |= WEBKIT_INPUT_HINT_UPPERCASE_CHARS;
    if (hints.contains(InputMethodState::Hint::UppercaseWords))
        wkHints |= WEBKIT_INPUT_HINT_UPPERCASE_WORDS;
    if (hints.contains(InputMethodState::Hint::UppercaseSentences))
        wkHints |= WEBKIT_INPUT_HINT_UPPERCASE_SENTENCES;
    if (hints.contains(InputMethodState::Hint::InhibitOnScreenKeyboard))
        wkHints |= WEBKIT_INPUT_HINT_INHIBIT_OSK;
    if (hints.contains(InputMethodState::Hint::Private))
        wkHints |= WEBKIT_INPUT_HINT_PRIVATE;
    return static_cast<WebKitInputHints>(wkHints);
}

void InputMethodFilter::notifyContentType()
{
    if (!isEnabled() || !m_context)
        return;

    g_object_freeze_notify(G_OBJECT(m_context.get()));
    webkit_input_method_context_set_input_purpose(m_context.get(), toWebKitPurpose(m_state->purpose));
    webkit_input_method_context_set_input_hints(m_context.get(), toWebKitHints(m_state->hints));
    webkit_input_method_context_set_enter_key_hint(m_context.get(), toWebKitEnterKeyHint(m_state->enterKeyHint));
    g_object_thaw_notify(G_OBJECT(m_context.get()));
}

void InputMethodFilter::notifyFocusedIn()
{
    if (!isEnabled() || !m_context)
        return;

    webkit_input_method_context_notify_focus_in(m_context.get());
}

void InputMethodFilter::notifyFocusedOut()
{
    if (!isEnabled() || !m_context)
        return;

    resetForFocusOut();
    webkit_input_method_context_notify_focus_out(m_context.get());
}

void InputMethodFilter::resetForFocusOut()
{
    if (!m_context)
        return;

    cancelComposition();
    m_cursorRect = { };
    m_editorStateSurrounding = std::nullopt;
    m_lastEditInEditorStateSurrounding = { };
    m_coveringEditorStateSurrounding = std::nullopt;
    m_pendingEdits.clear();
    m_surrounding = { };
}

WebPageProxy& InputMethodFilter::page() const
{
    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    return webkitWebViewGetPage(webView);
}

auto InputMethodFilter::editorStateSurrounding(const EditorState& editorState) -> Surrounding
{
    ASSERT(editorState.hasPostLayoutAndVisualData());
    const auto& postLayoutData = *editorState.postLayoutData;
    return { postLayoutData.surroundingContext, postLayoutData.surroundingContextCursorPosition, postLayoutData.surroundingContextSelectionPosition };
}

auto InputMethodFilter::editorStateSurroundingClipping(const EditorState& editorState) -> SurroundingClipping
{
    ASSERT(editorState.hasPostLayoutAndVisualData());
    const auto& postLayoutData = *editorState.postLayoutData;
    return { postLayoutData.surroundingContextIsClippedBefore, postLayoutData.surroundingContextIsClippedAfter };
}

// An editor state says which input method edits it includes. Once it includes all of them, it shows what the page did
// with them.
void InputMethodFilter::editorStateChanged(const EditorState& editorState)
{
    if (!isEnabled() || !m_context)
        return;

    bool includesAllEdits = page().editorStateIncludesAllInputMethodEdits();
    // A reset can make the input method edit again, and the state doesn't include those edits.
    auto lastEditIDBeforeReset = page().lastInputMethodEditID();

    // Once a state includes all edits, it shows what the page did with them. When that isn't what they were predicted
    // to leave, the page changed the field, for example it rewrote or rejected an edit, set the value or moved the
    // caret, and the input method's view of the field is wrong.
    bool pageChangedField = false;
    if (includesAllEdits && editorState.hasPostLayoutAndVisualData() && m_coveringEditorStateSurrounding) {
        bool isComplete;
        auto predicted = predictedSurrounding(*m_coveringEditorStateSurrounding, { }, isComplete);
        pageChangedField = isComplete && !surroundingMatchesPrediction(editorStateSurrounding(editorState), editorStateSurroundingClipping(editorState), predicted, m_coveringEditorStateClipping);
    }

    // The page ended the composition after the last edit, for example by moving the focus to another field, while the
    // input method still shows its preedit. Drop it, or the input method goes on composing on top of it.
    bool pageEndedComposition = !editorState.hasComposition && !m_preedit.text.isEmpty() && includesAllEdits;
    if (pageEndedComposition) {
        m_preedit = { };
        m_compositionResult = { };
    }
    if (pageEndedComposition || pageChangedField)
        webkit_input_method_context_reset(m_context.get());

    if (!editorState.hasPostLayoutAndVisualData())
        return;

    notifyCursorRect(editorState.visualData->caretRectAtStart);

    // The edits the state includes are now in its surrounding text. Once it includes all of them, it also shows what
    // the page did with them, for example that it rejected a commit, and nothing is left to replay. A state made while
    // an edit was being applied comes after the edit changed the text, unless the page changed it first, so the edit
    // isn't replayed again. Pending edits are kept until a state includes all of them, to tell what the page did.
    m_editorStateSurrounding = editorStateSurrounding(editorState);
    if (includesAllEdits) {
        m_coveringEditorStateSurrounding = m_editorStateSurrounding;
        m_coveringEditorStateClipping = editorStateSurroundingClipping(editorState);
        m_pendingEdits.removeAllMatching([&](auto& edit) { return edit.id <= lastEditIDBeforeReset; });
        m_lastEditInEditorStateSurrounding = lastEditIDBeforeReset;
    } else
        m_lastEditInEditorStateSurrounding = std::max(m_lastEditInEditorStateSurrounding, editorState.inputMethodEditBeingApplied.value_or(editorState.inputMethodEditID));
    notifyPredictedSurrounding();

    // Last, because the input method can edit or ask again from the callback of its request.
    if (!m_surroundingRequests.isEmpty())
        answerSurroundingRequests(editorState.inputMethodEditID, editorStateSurrounding(editorState));
}

// The input method asks what the page has after everything it did so far. Unlike the surrounding text it is told after
// each edit, which is a prediction, the answer is what the page reports once it applied those edits: the request is
// numbered and queued like an edit, and the first editor state that includes its number answers it.
void InputMethodFilter::requestSurrounding(GRefPtr<GTask>&& task)
{
    if (g_task_return_error_if_cancelled(task.get()))
        return;

    if (!isEnabled()) {
        g_task_return_new_error(task.get(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "%s", _("No editable element has the focus"));
        return;
    }

    m_surroundingRequests.removeAllMatching([](auto& request) {
        return !request->task;
    });

    Ref request = SurroundingRequest::create(WTF::move(task));
    // Cancelling ends the request at once, in the task's main context whatever thread cancels it. The source keeps the
    // request alive until the request ends.
    if (auto* cancellable = g_task_get_cancellable(request->task.get())) {
        request->cancelledSource = adoptGRef(g_cancellable_source_new(cancellable));
        g_source_set_callback(request->cancelledSource.get(), reinterpret_cast<GSourceFunc>(reinterpret_cast<GCallback>(+[](GCancellable*, SurroundingRequest* request) -> gboolean {
            if (auto task = request->takeTask())
                g_task_return_error_if_cancelled(task.get());
            return G_SOURCE_REMOVE;
        })), &request.copyRef().leakRef(), reinterpret_cast<GDestroyNotify>(+[](SurroundingRequest* request) {
            request->deref();
        }));
        g_source_attach(request->cancelledSource.get(), g_task_get_context(request->task.get()));
    }
    m_surroundingRequests.append(request);
    // No answer will come when the web process exits, or when the request is dropped with the key events it was waiting
    // for. The filter may be gone by then.
    page().requestEditorStateForInputMethod([request](bool applied) {
        if (applied)
            return;
        if (auto task = request->takeTask())
            g_task_return_new_error(task.get(), G_IO_ERROR, G_IO_ERROR_FAILED, "%s", _("The web process didn't answer"));
    });
    request->editID = page().lastInputMethodEditID();
}

GRefPtr<GTask> InputMethodFilter::SurroundingRequest::takeTask()
{
    auto task = std::exchange(this->task, nullptr);
    // Destroying the source can drop the last reference to this request.
    if (auto source = std::exchange(cancelledSource, nullptr))
        g_source_destroy(source.get());
    return task;
}

void InputMethodFilter::failSurroundingRequests(const char* message)
{
    for (auto& request : std::exchange(m_surroundingRequests, { })) {
        if (auto task = request->takeTask())
            g_task_return_new_error(task.get(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "%s", message);
    }
}

void InputMethodFilter::answerSurroundingRequests(InputMethodEditIdentifier lastEditInSurrounding, const Surrounding& surrounding)
{
    Vector<GRefPtr<GTask>> answered;
    m_surroundingRequests.removeAllMatching([&](auto& request) {
        if (!request->task)
            return true;
        if (request->editID > lastEditInSurrounding)
            return false;
        answered.append(request->takeTask());
        return true;
    });
    if (answered.isEmpty())
        return;

    auto utf8 = surroundingUTF8(surrounding);
    for (auto& task : answered)
        webkitInputMethodContextSurroundingRequestSucceeded(task.get(), byteCast<char>(utf8.text.span()), utf8.cursorIndex, utf8.selectionIndex);
}

// Called right after an edit was handed to the page, which numbers it unless it has no web process to send it to.
void InputMethodFilter::inputMethodEditWasMade(InputMethodEditIdentifier lastEditIDBefore, PendingEdit&& edit)
{
    auto editID = page().lastInputMethodEditID();
    if (editID == lastEditIDBefore)
        return;

    ASSERT(m_pendingEdits.isEmpty() || editID > m_pendingEdits.last().id);
    edit.id = editID;
    m_pendingEdits.append(WTF::move(edit));
    notifyPredictedSurrounding();
}

// Applies an edit to the surrounding text as WebPage applies it. The surrounding text leaves the composition out, with
// the cursor at its start. Returns false when the edit's effect can't be told here.
bool InputMethodFilter::applyPendingEdit(Surrounding& surrounding, const PendingEdit& edit)
{
    auto& text = surrounding.text;
    uint64_t length = text.length();
    uint64_t selectionStart = std::min({ surrounding.cursorPosition, surrounding.selectionPosition, length });
    uint64_t selectionEnd = std::min(std::max(surrounding.cursorPosition, surrounding.selectionPosition), length);
    auto replace = [&](uint64_t start, uint64_t end, StringView replacement) {
        text = makeString(StringView(text).left(start), replacement, StringView(text).substring(end));
        surrounding.cursorPosition = start + replacement.length();
        surrounding.selectionPosition = surrounding.cursorPosition;
    };
    auto splitsSurrogatePair = [&](uint64_t position) {
        return position && position < length && U16_IS_LEAD(text[position - 1]) && U16_IS_TRAIL(text[position]);
    };

    switch (edit.type) {
    case PendingEdit::Type::Commit:
        replace(selectionStart, selectionEnd, edit.text);
        return true;
    case PendingEdit::Type::Composition:
        // The composition replaces the selection and isn't part of the surrounding text.
        if (!edit.text.isEmpty())
            replace(selectionStart, selectionEnd, { });
        return true;
    case PendingEdit::Type::Delete:
    case PendingEdit::Type::SetSelection: {
        // Counted from the start of the selection, in the edit's unit; an offset before the start of the field does
        // nothing. A boundary inside a character is moved out of it.
        auto textBefore = StringView(text).left(selectionStart);
        auto textAfter = StringView(text).substring(selectionStart);
        auto startOffset = inputMethodOffsetInUTF16CodeUnits(textBefore, textAfter, edit.offset, edit.unit, edit.count ? InputMethodOffsetRounding::Backward : InputMethodOffsetRounding::Forward);
        auto endOffset = inputMethodOffsetInUTF16CodeUnits(textBefore, textAfter, edit.offset + edit.count, edit.unit, InputMethodOffsetRounding::Forward);
        if (!startOffset || !endOffset || *startOffset < -static_cast<int64_t>(selectionStart))
            return true;
        uint64_t start = std::min<uint64_t>(static_cast<int64_t>(selectionStart) + *startOffset, length);
        uint64_t end = std::min<uint64_t>(static_cast<int64_t>(selectionStart) + *endOffset, length);
        if (start == end) {
            if (splitsSurrogatePair(start))
                end = ++start;
        } else {
            if (splitsSurrogatePair(start))
                --start;
            if (splitsSurrogatePair(end))
                ++end;
        }
        if (edit.type == PendingEdit::Type::Delete)
            replace(start, end, { });
        else {
            surrounding.cursorPosition = start;
            surrounding.selectionPosition = end;
        }
        return true;
    }
    case PendingEdit::Type::Key:
        return false;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

// Whether a state's surrounding text is what the edits were predicted to leave. Editing turns a space into a no-break
// space and back as text is added around it, which isn't a change. On a side where a surrounding text is clipped, its
// window moves with the selection, so only the text both have next to the selection is compared there; a side that
// isn't clipped can't be shorter than a clipped one.
bool InputMethodFilter::surroundingMatchesPrediction(const Surrounding& surrounding, SurroundingClipping clipping, const Surrounding& predicted, SurroundingClipping predictedClipping)
{
    struct Parts {
        StringView before;
        StringView selected;
        StringView after;
        bool cursorAtStart;
    };
    auto parts = [](const Surrounding& surrounding) -> Parts {
        StringView text = surrounding.text;
        uint64_t length = text.length();
        auto cursor = std::min(surrounding.cursorPosition, length);
        auto selection = std::min(surrounding.selectionPosition, length);
        auto [start, end] = std::minmax(cursor, selection);
        return { text.left(start), text.substring(start, end - start), text.substring(end), cursor == start };
    };
    auto normalized = [](StringView text) {
        return makeStringByReplacingAll(text.toString(), WTF::Unicode::noBreakSpace, WTF::Unicode::space);
    };

    enum class Side : bool { Before, After };
    auto sideMatches = [&](StringView actual, bool isClipped, StringView expected, bool isExpectedClipped, Side side) {
        if ((!isClipped && isExpectedClipped && actual.length() < expected.length()) || (isClipped && !isExpectedClipped && expected.length() < actual.length()))
            return false;
        if (isClipped || isExpectedClipped) {
            auto length = std::min(actual.length(), expected.length());
            actual = side == Side::Before ? actual.right(length) : actual.left(length);
            expected = side == Side::Before ? expected.right(length) : expected.left(length);
        }
        return normalized(actual) == normalized(expected);
    };

    auto actual = parts(surrounding);
    auto expected = parts(predicted);
    return actual.cursorAtStart == expected.cursorAtStart && normalized(actual.selected) == normalized(expected.selected)
        && sideMatches(actual.before, clipping.before, expected.before, predictedClipping.before, Side::Before)
        && sideMatches(actual.after, clipping.after, expected.after, predictedClipping.after, Side::After);
}

// Tells the input method what the field will contain once the page applies the edits handed to it: the last editor
// state's surrounding text with the edits it doesn't include replayed on top, up to the first one whose effect can't
// be told here. The next state that includes all of them replaces it.
void InputMethodFilter::notifyPredictedSurrounding()
{
    if (!m_editorStateSurrounding)
        return;

    if (m_isNotifyingSurrounding) {
        m_surroundingChangedWhileNotifying = true;
        return;
    }

    bool isComplete;
    notifySurrounding(predictedSurrounding(*m_editorStateSurrounding, m_lastEditInEditorStateSurrounding, isComplete));
}

// A surrounding text with the pending edits it doesn't include replayed on top, up to the first one whose effect can't
// be told here; isComplete says whether all of them were replayed.
auto InputMethodFilter::predictedSurrounding(const Surrounding& base, InputMethodEditIdentifier lastEditInBase, bool& isComplete) const -> Surrounding
{
    auto surrounding = base;
    isComplete = true;
    for (const auto& edit : m_pendingEdits) {
        if (edit.id <= lastEditInBase)
            continue;
        if (!applyPendingEdit(surrounding, edit)) {
            isComplete = false;
            break;
        }
    }
    return surrounding;
}

void InputMethodFilter::notifyCursorRect(const IntRect& cursorRect)
{
    if (!isEnabled() || !m_context)
        return;

    // Don't notify cursor area when cursorRect is default-initialized (location and size are all 0).
    if (!cursorRect.x() && !cursorRect.y() && !cursorRect.width() && !cursorRect.height())
        return;

    if (cursorRect == m_cursorRect)
        return;

    m_cursorRect = cursorRect;
    auto translatedRect = platformTransformCursorRectToViewCoordinates(cursorRect);
    webkit_input_method_context_notify_cursor_area(m_context.get(), translatedRect.x(), translatedRect.y(), translatedRect.width(), translatedRect.height());
}

// The surrounding text as the input method context API has it: UTF-8, with the positions as byte indexes.
auto InputMethodFilter::surroundingUTF8(const Surrounding& surrounding) -> SurroundingUTF8
{
    const auto& text = surrounding.text;
    auto cursorPosition = surrounding.cursorPosition;
    auto selectionPosition = surrounding.selectionPosition;
    auto textUTF8 = makeUTF8CString(text);
    unsigned cursorIndex = cursorPosition != text.length() ? utf8Length(StringView(text).left(cursorPosition)) : textUTF8.length();
    unsigned selectionIndex = cursorIndex;
    if (cursorPosition != selectionPosition)
        selectionIndex = selectionPosition != text.length() ? utf8Length(StringView(text).left(selectionPosition)) : textUTF8.length();
    return { WTF::move(textUTF8), cursorIndex, selectionIndex };
}

void InputMethodFilter::notifySurrounding(const Surrounding& surrounding)
{
    if (surrounding == m_surrounding)
        return;

    m_surrounding = surrounding;

    auto utf8 = surroundingUTF8(m_surrounding);
    auto textCharacters = byteCast<char>(utf8.text.span());
    {
        SetForScope isNotifyingSurrounding(m_isNotifyingSurrounding, true);
        webkit_input_method_context_notify_surrounding(m_context.get(), textCharacters.data(), textCharacters.size(), utf8.cursorIndex, utf8.selectionIndex);
    }

    // The input method can edit from inside the notification, for example to replace what was just typed.
    if (std::exchange(m_surroundingChangedWhileNotifying, false))
        notifyPredictedSurrounding();
}

void InputMethodFilter::preeditStarted()
{
    if (!isEnabled())
        return;

    if (m_filteringContext.isActive)
        m_filteringContext.preeditChanged = true;

    m_preedit = { };
}

void InputMethodFilter::preeditChanged()
{
    if (!isEnabled())
        return;

    if (m_filteringContext.isActive)
        m_filteringContext.preeditChanged = true;

    GUniqueOutPtr<gchar> preeditText;
    GList* underlines = nullptr;
    unsigned cursorOffset;
    webkit_input_method_context_get_preedit(m_context.get(), &preeditText.outPtr(), &underlines, &cursorOffset);

    auto newPreedit = GMallocString::unsafeAdoptFromUTF8(WTF::move(preeditText));
    auto text = String::fromUTF8(newPreedit.span());
    // Input methods count the cursor and the underlines in code points; an offset past the end is the end.
    auto offsetInUTF16CodeUnits = [&](unsigned offset) -> unsigned {
        return *inputMethodOffsetInUTF16CodeUnits({ }, text, offset, InputMethodOffsetUnit::CodePoints, InputMethodOffsetRounding::Forward);
    };
    auto newCursorOffset = offsetInUTF16CodeUnits(cursorOffset);
    Vector<CompositionUnderline> newUnderlines;
    if (underlines) {
        for (auto* it = underlines; it; it = g_list_next(it)) {
            auto underline = webkitInputMethodUnderlineGetCompositionUnderline(static_cast<WebKitInputMethodUnderline*>(it->data));
            underline.startOffset = offsetInUTF16CodeUnits(underline.startOffset);
            underline.endOffset = offsetInUTF16CodeUnits(underline.endOffset);
            newUnderlines.append(WTF::move(underline));
        }
        g_list_free_full(underlines, reinterpret_cast<GDestroyNotify>(webkit_input_method_underline_free));
    } else
        newUnderlines.append(CompositionUnderline(0, text.length(), CompositionUnderlineColor::TextColor, Color(Color::black), false));

    // The input method can move its caret or change the underlines without changing the preedit text.
    if (newPreedit == makeUTF8CString(m_preedit.text) && (text.isEmpty() || (newCursorOffset == m_preedit.cursorOffset && newUnderlines == m_preedit.underlines)))
        return;

    m_preedit.text = WTF::move(text);
    m_preedit.cursorOffset = newCursorOffset;
    m_preedit.underlines = WTF::move(newUnderlines);

    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    auto lastEditID = page().lastInputMethodEditID();
    webkitWebViewSetComposition(webView, m_preedit.text, m_preedit.underlines, EditingRange(m_preedit.cursorOffset, 0));
    inputMethodEditWasMade(lastEditID, { PendingEdit::Type::Composition, m_preedit.text });
}

void InputMethodFilter::preeditFinished()
{
    if (!isEnabled())
        return;

    if (m_filteringContext.isActive)
        m_filteringContext.preeditChanged = true;

    bool wasEmpty = m_preedit.text.isEmpty();
    m_preedit = { };

    if (wasEmpty)
        return;

    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    webkitWebViewSetComposition(webView, { }, { }, EditingRange(0, 0));
}

void InputMethodFilter::committed(const char* compositionString)
{
    if (!isEnabled())
        return;

    m_compositionResult = String::fromUTF8(compositionString);
    bool preeditWasEmpty = m_preedit.text.isEmpty();
    m_preedit = { };

    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    if (m_filteringContext.isActive) {
        if (!m_filteringContext.preeditChanged && preeditWasEmpty && m_compositionResult.length() == 1)
            return;
    }
    auto lastEditID = page().lastInputMethodEditID();
    webkitWebViewConfirmComposition(webView, m_compositionResult);
    inputMethodEditWasMade(lastEditID, { PendingEdit::Type::Commit, std::exchange(m_compositionResult, { }) });
}

void InputMethodFilter::deleteSurrounding(int offset, unsigned count, InputMethodOffsetUnit unit)
{
    if (!isEnabled())
        return;

    // The web process removes the composition before deleting, so a preedit sent again is a new one.
    m_preedit = { };

    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    auto lastEditID = page().lastInputMethodEditID();
    webkitWebViewDeleteSurrounding(webView, offset, count, unit);
    inputMethodEditWasMade(lastEditID, { PendingEdit::Type::Delete, { }, offset, count, unit });
}

void InputMethodFilter::setSelection(int start, int end, InputMethodOffsetUnit unit)
{
    if (!isEnabled())
        return;

    // The web process removes the composition before moving the selection, so a preedit sent again is a new one.
    m_preedit = { };

    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    auto lastEditID = page().lastInputMethodEditID();
    webkitWebViewSetSelectionForInputMethod(webView, start, end, unit);
    // The input method moved the selection itself, so the state that shows it there isn't a change by the page.
    int64_t first = std::min(start, end);
    int64_t last = std::max(start, end);
    inputMethodEditWasMade(lastEditID, { PendingEdit::Type::SetSelection, { }, first, static_cast<unsigned>(last - first), unit });
}

void InputMethodFilter::cancelComposition()
{
    if (m_preedit.text.isNull())
        return;

    auto* webView = webkitInputMethodContextGetWebView(m_context.get());
    ASSERT(webView);
    auto lastEditID = page().lastInputMethodEditID();
    webkitWebViewCancelComposition(webView, m_preedit.text);
    // The page keeps the composition's text.
    inputMethodEditWasMade(lastEditID, { PendingEdit::Type::Commit, m_preedit.text });
    m_preedit = { };
    m_compositionResult = { };
    webkit_input_method_context_reset(m_context.get());
}

} // namespace WebKit
