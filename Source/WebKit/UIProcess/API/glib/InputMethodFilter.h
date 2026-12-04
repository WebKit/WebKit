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

#pragma once

#include "IdentifierTypes.h"
#include "InputMethodState.h"
#include <WebCore/CompositionUnderline.h>
#include <WebCore/IntRect.h>
#include <wtf/Noncopyable.h>
#include <wtf/Vector.h>
#include <wtf/glib/GRefPtr.h>

typedef struct _WebKitInputMethodContext WebKitInputMethodContext;

#if PLATFORM(GTK)
#if USE(GTK4)
typedef struct _GdkEvent GdkEvent;
#else
typedef union _GdkEvent GdkEvent;
#endif
#elif PLATFORM(WPE)
struct wpe_input_keyboard_event;
#endif

namespace WebKit {

class NativeWebKeyboardEvent;
class WebPageProxy;
struct EditorState;

class InputMethodFilter {
    WTF_MAKE_NONCOPYABLE(InputMethodFilter);
public:

    InputMethodFilter() = default;
    ~InputMethodFilter();

    void setContext(WebKitInputMethodContext*);
    WebKitInputMethodContext* context() const { return m_context.get(); }

    void setState(std::optional<InputMethodState>&&);

#if PLATFORM(GTK)
    using PlatformEventKey = GdkEvent;
#elif PLATFORM(WPE)
    using PlatformEventKey = void;

#if ENABLE(WPE_PLATFORM)
    void setUseWPEPlatformEvents(bool useWPEPlatformEvents) { m_useWPEPlatformEvents = useWPEPlatformEvents; }
#endif
#endif
    struct FilterResult {
        bool handled { false };
        String keyText;
    };
    FilterResult filterKeyEvent(PlatformEventKey*);
    void sendKeyEvent(WebPageProxy&, Ref<NativeWebKeyboardEvent>&&);

#if PLATFORM(GTK)
    FilterResult filterKeyEvent(unsigned type, unsigned keyval, unsigned keycode, unsigned modifiers);
#endif

    void notifyFocusedIn();
    void notifyFocusedOut();
    void notifyMouseButtonPress();
    void editorStateChanged(const EditorState&);

    void cancelComposition();

private:
    static void preeditStartedCallback(InputMethodFilter*);
    static void preeditChangedCallback(InputMethodFilter*);
    static void preeditFinishedCallback(InputMethodFilter*);
    static void committedCallback(InputMethodFilter*, const char*);
    static void deleteSurroundingCallback(InputMethodFilter*, int offset, unsigned characterCount);
    static void setSelectionCallback(InputMethodFilter*, int start, int end);

    void preeditStarted();
    void preeditChanged();
    void preeditFinished();
    void committed(const char*);
    void deleteSurrounding(int offset, unsigned characterCount);
    void setSelection(int start, int end);

    struct Surrounding {
        String text;
        uint64_t cursorPosition { 0 };
        uint64_t selectionPosition { 0 };

        bool operator==(const Surrounding&) const = default;
    };

    // An edit handed to the page that the last editor state doesn't include yet.
    struct PendingEdit {
        // Key is a key press whose effect can't be told here. SetSelection selects count code units at offset.
        enum class Type : uint8_t { Commit, Delete, SetSelection, Composition, Key };
        Type type;
        String text;
        int64_t offset { 0 };
        unsigned count { 0 };
        InputMethodEditIdentifier id { };
    };

    WebPageProxy& page() const;
    void inputMethodEditWasMade(InputMethodEditIdentifier lastEditIDBefore, PendingEdit&&);
    static bool applyPendingEdit(Surrounding&, const PendingEdit&);
    // Whether the field goes on before or after a surrounding text, which is limited in length.
    struct SurroundingClipping {
        bool before { false };
        bool after { false };
    };
    static bool surroundingMatchesPrediction(const Surrounding&, SurroundingClipping, const Surrounding& predicted, SurroundingClipping predictedClipping);
    static Surrounding editorStateSurrounding(const EditorState&);
    static SurroundingClipping editorStateSurroundingClipping(const EditorState&);
    Surrounding predictedSurrounding(const Surrounding&, InputMethodEditIdentifier lastEditInSurrounding, bool& isComplete) const;
    void notifyPredictedSurrounding();
    void notifySurrounding(const Surrounding&);
    void notifyCursorRect(const WebCore::IntRect&);

    bool isEnabled() const { return !!m_state; }
    bool isViewFocused() const;

    void notifyContentType();
    void resetForFocusOut();

    WebCore::IntRect platformTransformCursorRectToViewCoordinates(const WebCore::IntRect&);
    bool platformEventKeyIsKeyPress(PlatformEventKey*) const;

    std::optional<InputMethodState> m_state;
    GRefPtr<WebKitInputMethodContext> m_context;

    struct {
        String text;
        Vector<WebCore::CompositionUnderline> underlines;
        unsigned cursorOffset;
    } m_preedit;

    struct {
        bool isActive { false };
        bool preeditChanged { false };
#if PLATFORM(GTK) && USE(GTK4)
        bool isFakeKeyEventForTesting { false };
#endif
    } m_filteringContext;

    String m_compositionResult;
    bool m_keyPressPassedThrough { false };
    WebCore::IntRect m_cursorRect;

    // The surrounding text of the last editor state, and the last edit it includes.
    std::optional<Surrounding> m_editorStateSurrounding;
    InputMethodEditIdentifier m_lastEditInEditorStateSurrounding;
    // The surrounding text of the last editor state that included all edits.
    std::optional<Surrounding> m_coveringEditorStateSurrounding;
    SurroundingClipping m_coveringEditorStateClipping;
    // The edits handed to the page since that state.
    Vector<PendingEdit> m_pendingEdits;
    Surrounding m_surrounding;
    bool m_isNotifyingSurrounding { false };
    bool m_surroundingChangedWhileNotifying { false };

#if ENABLE(WPE_PLATFORM)
    bool m_useWPEPlatformEvents { false };
#endif
};

} // namespace WebKit
