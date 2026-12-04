/*
 * Copyright (C) 2026 Igalia S.L.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(TOUCH_EVENTS)

#include <WebCore/FloatPoint.h>
#include <WebCore/FloatSize.h>
#include <optional>

namespace WebKit {

class WebTouchEvent;

// Detects the touchscreen gestures of a web view from the touch events that the page did not handle,
// as WPE's GestureDetector does. Since the events reach it only after the web process has answered,
// a page prevents a gesture by cancelling its touch events.
//
// A touch of one finger is a tap until it moves farther than the drag threshold, and then a drag.
// A second finger turns a tap into a zoom, which follows the first two fingers and changes the scale once
// their distance has changed by more than the drag threshold. Once a drag has begun, other fingers don't
// stop it, as in WPE and iOS.
class TouchGestureDetector {
public:
    enum class Gesture : uint8_t { None, Tap, Drag, Zoom };

    // What happened to the gesture with the last event.
    enum class Phase : uint8_t {
        None,
        Began,
        Changed,
        // The fingers of the gesture were lifted. For a tap, this is when it is complete.
        Ended,
        // The touch was cancelled.
        Cancelled,
    };

    void handleEvent(const WebTouchEvent&, double dragThreshold);
    void reset();

    Gesture gesture() const { return m_gesture; }
    Phase phase() const { return m_phase; }

    // Whether the fingers of the gesture are still down.
    bool isActive() const { return !!m_firstTouch; }

    // Tap and drag.
    WebCore::FloatPoint startPosition() const { return m_startPosition; }
    WebCore::FloatPoint position() const { return m_position; }
    WebCore::FloatSize delta() const { return m_delta; }

    // Zoom.
    double scale() const { return m_scale; }
    WebCore::FloatPoint zoomCenter() const { return m_zoomCenter; }

private:
    void handleTouchStart(const WebTouchEvent&);
    void handleTouchMove(const WebTouchEvent&, double dragThreshold);
    void handleTouchEnd(const WebTouchEvent&);
    void cancel();
    bool updateZoom(const WebTouchEvent&);

    Gesture m_gesture { Gesture::None };
    Phase m_phase { Phase::None };
    std::optional<uint32_t> m_firstTouch;
    std::optional<uint32_t> m_secondTouch;
    WebCore::FloatPoint m_startPosition;
    WebCore::FloatPoint m_position;
    WebCore::FloatSize m_delta;
    WebCore::FloatPoint m_firstZoomPosition;
    WebCore::FloatPoint m_secondZoomPosition;
    double m_initialZoomDistance { 0 };
    double m_scale { 1 };
    bool m_zoomStarted { false };
    WebCore::FloatPoint m_zoomCenter;
};

} // namespace WebKit

#endif // ENABLE(TOUCH_EVENTS)
