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

#include "config.h"
#include "TouchGestureDetector.h"

#if ENABLE(TOUCH_EVENTS)

#include "WebTouchEvent.h"
#include <cmath>

namespace WebKit {
using namespace WebCore;

static const WebPlatformTouchPoint* findTouchPoint(const WebTouchEvent& event, uint32_t id)
{
    for (auto& touchPoint : event.touchPoints()) {
        if (touchPoint.id() == id)
            return &touchPoint;
    }
    return nullptr;
}

// Rounded, as WPE's GestureDetector does, so that the deltas of a drag add up to the whole move.
static FloatPoint roundedPosition(const WebPlatformTouchPoint& touchPoint)
{
    return FloatPoint(std::round(touchPoint.position().x()), std::round(touchPoint.position().y()));
}

static bool isEnded(const WebPlatformTouchPoint& touchPoint)
{
    return touchPoint.state() == WebPlatformTouchPoint::State::Released || touchPoint.state() == WebPlatformTouchPoint::State::Cancelled;
}

void TouchGestureDetector::handleEvent(const WebTouchEvent& event, double dragThreshold)
{
    m_phase = Phase::None;
    m_delta = { };

    switch (event.type()) {
    case WebEventType::TouchStart:
        handleTouchStart(event);
        break;
    case WebEventType::TouchMove:
        handleTouchMove(event, dragThreshold);
        break;
    case WebEventType::TouchEnd:
        handleTouchEnd(event);
        break;
    case WebEventType::TouchCancel:
        cancel();
        break;
    default:
        break;
    }
}

void TouchGestureDetector::reset()
{
    *this = { };
}

void TouchGestureDetector::cancel()
{
    bool wasActive = isActive() && m_gesture != Gesture::None;
    auto gesture = m_gesture;
    reset();
    if (wasActive) {
        m_gesture = gesture;
        m_phase = Phase::Cancelled;
    }
}

void TouchGestureDetector::handleTouchStart(const WebTouchEvent& event)
{
    Vector<const WebPlatformTouchPoint*> pressedPoints;
    for (auto& touchPoint : event.touchPoints()) {
        if (touchPoint.state() == WebPlatformTouchPoint::State::Pressed)
            pressedPoints.append(&touchPoint);
    }
    if (pressedPoints.isEmpty())
        return;

    bool startsTouchSequence = pressedPoints.size() == event.touchPoints().size();
    if (startsTouchSequence || !isActive()) {
        reset();
        if (!startsTouchSequence)
            return;

        m_firstTouch = pressedPoints[0]->id();
        m_startPosition = roundedPosition(*pressedPoints[0]);
        m_position = m_startPosition;
        if (pressedPoints.size() == 1) {
            m_gesture = Gesture::Tap;
            m_phase = Phase::Began;
            return;
        }

        // Several fingers touched down together.
        m_secondTouch = pressedPoints[1]->id();
    } else {
        // Another finger touched down during the gesture. As in WPE and iOS, it doesn't stop a pan that has
        // started: the drag goes on following the first finger.
        if (m_gesture == Gesture::Drag || m_gesture == Gesture::Zoom)
            return;
        if (m_gesture != Gesture::Tap || event.touchPoints().size() != 2) {
            reset();
            return;
        }
        m_secondTouch = pressedPoints[0]->id();
    }

    m_gesture = Gesture::Zoom;
    m_initialZoomDistance = 0;
    if (!updateZoom(event)) {
        reset();
        return;
    }
    m_initialZoomDistance = std::hypot(m_secondZoomPosition.x() - m_firstZoomPosition.x(), m_secondZoomPosition.y() - m_firstZoomPosition.y());
    if (!m_initialZoomDistance) {
        reset();
        return;
    }
    m_scale = 1;
    m_phase = Phase::Began;
}

bool TouchGestureDetector::updateZoom(const WebTouchEvent& event)
{
    auto* first = m_firstTouch ? findTouchPoint(event, *m_firstTouch) : nullptr;
    auto* second = m_secondTouch ? findTouchPoint(event, *m_secondTouch) : nullptr;
    if (!first || !second)
        return false;

    m_firstZoomPosition = FloatPoint(first->position().x(), first->position().y());
    m_secondZoomPosition = FloatPoint(second->position().x(), second->position().y());
    m_zoomCenter = FloatPoint((m_firstZoomPosition.x() + m_secondZoomPosition.x()) / 2, (m_firstZoomPosition.y() + m_secondZoomPosition.y()) / 2);
    if (m_initialZoomDistance)
        m_scale = std::hypot(m_secondZoomPosition.x() - m_firstZoomPosition.x(), m_secondZoomPosition.y() - m_firstZoomPosition.y()) / m_initialZoomDistance;
    return true;
}

void TouchGestureDetector::handleTouchMove(const WebTouchEvent& event, double dragThreshold)
{
    if (!isActive())
        return;

    switch (m_gesture) {
    case Gesture::None:
        return;
    case Gesture::Tap: {
        auto* touchPoint = findTouchPoint(event, *m_firstTouch);
        if (!touchPoint)
            return;
        auto position = roundedPosition(*touchPoint);
        // The same check as gtk_drag_check_threshold().
        if (std::abs(position.x() - m_startPosition.x()) <= dragThreshold && std::abs(position.y() - m_startPosition.y()) <= dragThreshold)
            return;
        m_gesture = Gesture::Drag;
        m_phase = Phase::Began;
        m_delta = position - m_startPosition;
        m_position = position;
        return;
    }
    case Gesture::Drag: {
        auto* touchPoint = findTouchPoint(event, *m_firstTouch);
        if (!touchPoint)
            return;
        auto position = roundedPosition(*touchPoint);
        m_phase = Phase::Changed;
        m_delta = position - m_position;
        m_position = position;
        return;
    }
    case Gesture::Zoom: {
        if (!m_initialZoomDistance || !updateZoom(event))
            return;
        // As Android's ScaleGestureDetector, don't zoom until the distance between the fingers changes by more than
        // the drag threshold, so that fingers that hardly move, as when they tap together, don't zoom.
        if (!m_zoomStarted) {
            double distance = m_scale * m_initialZoomDistance;
            if (std::abs(distance - m_initialZoomDistance) <= dragThreshold) {
                m_scale = 1;
                return;
            }
            m_zoomStarted = true;
        }
        m_phase = Phase::Changed;
        return;
    }
    }
}

void TouchGestureDetector::handleTouchEnd(const WebTouchEvent& event)
{
    if (!isActive())
        return;

    auto* first = findTouchPoint(event, *m_firstTouch);
    bool firstEnded = first && isEnded(*first);
    bool secondEnded = false;
    if (m_secondTouch) {
        auto* second = findTouchPoint(event, *m_secondTouch);
        secondEnded = second && isEnded(*second);
    }

    switch (m_gesture) {
    case Gesture::None:
        return;
    case Gesture::Tap:
        if (!firstEnded)
            return;
        m_position = m_startPosition;
        m_phase = Phase::Ended;
        break;
    case Gesture::Drag:
        if (!firstEnded)
            return;
        m_delta = roundedPosition(*first) - m_position;
        m_position = roundedPosition(*first);
        m_phase = Phase::Ended;
        break;
    case Gesture::Zoom:
        if (!firstEnded && !secondEnded)
            return;
        m_phase = Phase::Ended;
        break;
    }

    // The gesture stays for the caller to read, but the next touch starts a new one.
    m_firstTouch = std::nullopt;
    m_secondTouch = std::nullopt;
}

} // namespace WebKit

#endif // ENABLE(TOUCH_EVENTS)
