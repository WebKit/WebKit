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
#include "WPEGestureDetector.h"
#include "WPEDisplay.h"
#include "WPESettings.h"

#include <cmath>
#include <utility>

namespace WPE {

static uint32_t dragThreshold(WPEEvent* event)
{
    auto* settings = wpe_display_get_settings(wpe_view_get_display(wpe_event_get_view(event)));
    return wpe_settings_get_uint32(settings, WPE_SETTING_DRAG_THRESHOLD, nullptr);
}

static double distance(const GestureDetector::Position& a, const GestureDetector::Position& b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

bool GestureDetector::handleEvent(WPEEvent* event)
{
    auto sequenceId = wpe_event_touch_get_sequence_id(event);
    auto eventType = wpe_event_get_event_type(event);

    auto getPosition = [&] -> std::optional<Position> {
        double x, y;
        if (!wpe_event_get_position(event, &x, &y))
            return { };
        // Return rounded positions to avoid accumulated rounding errors of deltas.
        return Position { std::round(x), std::round(y) };
    };

    if (m_remainingSequenceId) {
        if (*m_remainingSequenceId == sequenceId) {
            if (eventType == WPE_EVENT_TOUCH_MOVE) {
                if (auto position = getPosition())
                    m_firstFingerPosition = position;
                return false;
            }
            reset();
            if (eventType != WPE_EVENT_TOUCH_DOWN)
                return false;
        } else {
            auto position = getPosition();
            if (eventType != WPE_EVENT_TOUCH_DOWN || !position)
                return false;
            // Another finger touched down again: begin a new zoom.
            m_sequenceId = std::exchange(m_remainingSequenceId, std::nullopt);
            beginZoom(sequenceId, *position);
            return true;
        }
    }

    if (m_gesture == WPE_GESTURE_ZOOM && m_sequenceId) {
        // If a finger of the zoom touches down again, the end of its previous sequence was missed: start over.
        bool isMissedEnd = eventType == WPE_EVENT_TOUCH_DOWN && (sequenceId == *m_sequenceId || sequenceId == *m_secondSequenceId);
        if (!isMissedEnd)
            return handleZoomEvent(event, getPosition());
        reset();
    }

    if (m_sequenceId && *m_sequenceId != sequenceId) {
        // A second finger turns a tap into a zoom, but it doesn't stop a drag that has begun.
        if (eventType != WPE_EVENT_TOUCH_DOWN || m_gesture != WPE_GESTURE_TAP)
            return false;
        auto position = getPosition();
        if (!position)
            return false;
        beginZoom(sequenceId, *position);
        return true;
    }

    switch (eventType) {
    case WPE_EVENT_TOUCH_DOWN:
        reset();
        if (auto position = getPosition()) {
            m_gesture = WPE_GESTURE_TAP;
            m_position = position;
            m_firstFingerPosition = position;
            m_sequenceId = sequenceId;
        }
        break;
    case WPE_EVENT_TOUCH_CANCEL:
        reset();
        break;
    case WPE_EVENT_TOUCH_MOVE:
        if (!m_sequenceId)
            return false;
        if (auto position = getPosition(); position && m_position) {
            m_firstFingerPosition = position;
            if (m_gesture != WPE_GESTURE_DRAG && distance(*position, *m_position) > dragThreshold(event)) {
                m_gesture = WPE_GESTURE_DRAG;
                m_nextDeltaReferencePosition = m_position;
                m_dragBegin = true;
            } else if (m_gesture == WPE_GESTURE_DRAG)
                m_dragBegin = false;
            if (m_gesture == WPE_GESTURE_DRAG) {
                m_delta = { position->x - m_nextDeltaReferencePosition->x, position->y - m_nextDeltaReferencePosition->y };
                m_nextDeltaReferencePosition = position;
            }
        } else
            reset();
        break;
    case WPE_EVENT_TOUCH_UP:
        if (!m_sequenceId)
            return false;
        if (auto position = getPosition(); position && m_position) {
            if (m_gesture == WPE_GESTURE_DRAG)
                m_delta = { position->x - m_nextDeltaReferencePosition->x, position->y - m_nextDeltaReferencePosition->y };
        } else
            reset();
        m_sequenceId = std::nullopt; // We can accept new sequence at this point.
        break;
    default:
        RELEASE_ASSERT_NOT_REACHED();
    }

    return true;
}

void GestureDetector::beginZoom(uint32_t sequenceId, const Position& position)
{
    m_gesture = WPE_GESTURE_ZOOM;
    m_secondSequenceId = sequenceId;
    m_secondFingerPosition = position;
    m_position = { (m_firstFingerPosition->x + position.x) / 2, (m_firstFingerPosition->y + position.y) / 2 };
    m_firstFingerZoomOrigin = m_firstFingerPosition;
    m_lastMovedSequenceId = std::nullopt;
    m_initialZoomDistance = distance(*m_firstFingerPosition, position);
    m_zoomStarted = false;
    m_scale = 1;
}

bool GestureDetector::handleZoomEvent(WPEEvent* event, const std::optional<Position>& position)
{
    auto sequenceId = wpe_event_touch_get_sequence_id(event);
    bool isFirstFinger = sequenceId == *m_sequenceId;
    if (!isFirstFinger && sequenceId != *m_secondSequenceId)
        return false;

    switch (wpe_event_get_event_type(event)) {
    case WPE_EVENT_TOUCH_MOVE: {
        if (!position)
            return false;
        (isFirstFinger ? m_firstFingerPosition : m_secondFingerPosition) = position;
        m_position = { (m_firstFingerPosition->x + m_secondFingerPosition->x) / 2, (m_firstFingerPosition->y + m_secondFingerPosition->y) / 2 };

        auto currentDistance = distance(*m_firstFingerPosition, *m_secondFingerPosition);
        if (m_zoomStarted) {
            m_scale = currentDistance / m_initialZoomDistance;
            return true;
        }

        // The fingers report their moves one after the other. After the first one of them, their distance is
        // not meaningful yet, so wait for the other finger, or for the same one again if the other is still.
        if (std::exchange(m_lastMovedSequenceId, sequenceId))
            updatePendingZoom(event);
        return true;
    }
    case WPE_EVENT_TOUCH_UP:
        // The gesture stays for the caller to read.
        m_remainingSequenceId = isFirstFinger ? m_secondSequenceId : m_sequenceId;
        if (isFirstFinger)
            m_firstFingerPosition = m_secondFingerPosition;
        m_sequenceId = std::nullopt;
        m_secondSequenceId = std::nullopt;
        return true;
    case WPE_EVENT_TOUCH_CANCEL:
        reset();
        return true;
    default:
        return false;
    }
}

void GestureDetector::updatePendingZoom(WPEEvent* event)
{
    if (*m_lastMovedSequenceId != wpe_event_touch_get_sequence_id(event))
        m_lastMovedSequenceId = std::nullopt;

    // Don't zoom until the distance between the fingers changes by more than the drag threshold, so that
    // fingers that hardly move, as when they tap together, don't zoom. The scale is relative to the distance
    // at that point, so that the zoom begins smoothly.
    auto threshold = dragThreshold(event);
    auto currentDistance = distance(*m_firstFingerPosition, *m_secondFingerPosition);
    if (currentDistance && std::abs(currentDistance - m_initialZoomDistance) > threshold) {
        m_initialZoomDistance = currentDistance;
        m_zoomStarted = true;
        return;
    }

    if (distance(*m_firstFingerPosition, *m_firstFingerZoomOrigin) <= threshold)
        return;

    // The fingers move together: drag with the first one, and ignore the other one from now on.
    m_gesture = WPE_GESTURE_DRAG;
    m_position = m_firstFingerZoomOrigin;
    m_delta = { m_firstFingerPosition->x - m_position->x, m_firstFingerPosition->y - m_position->y };
    m_nextDeltaReferencePosition = m_firstFingerPosition;
    m_dragBegin = true;
    m_secondSequenceId = std::nullopt;
    m_scale = std::nullopt;
}

void GestureDetector::reset()
{
    m_gesture = WPE_GESTURE_NONE;
    m_sequenceId = std::nullopt;
    m_position = std::nullopt;
    m_nextDeltaReferencePosition = std::nullopt;
    m_delta = std::nullopt;
    m_dragBegin = std::nullopt;
    m_secondSequenceId = std::nullopt;
    m_firstFingerPosition = std::nullopt;
    m_secondFingerPosition = std::nullopt;
    m_scale = std::nullopt;
    m_firstFingerZoomOrigin = std::nullopt;
    m_lastMovedSequenceId = std::nullopt;
    m_initialZoomDistance = 0;
    m_zoomStarted = false;
    m_remainingSequenceId = std::nullopt;
}

} // namespace WPE
