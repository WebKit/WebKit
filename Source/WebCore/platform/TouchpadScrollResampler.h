/*
 * Copyright (C) 2026 Chaitanya Dhotre.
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
 * THIS SOFTWARE IS PROVIDED BY THE AUTHORS ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/FloatSize.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace WebCore {

// Touchpads report movement at their own rate (often 125-140 Hz), which is
// not the display's. Applying each event as it arrives leaves some frames
// with no movement and others with two events' worth: a stop-go judder that
// is easiest to see in slow drags. This keeps the finger path (cumulative
// delta against event time) and, for each display frame, returns how far to
// scroll to reach where the fingers were shortly before that frame.
//
// Sampling about one event interval in the past means there is nearly always
// an event on either side to interpolate between. Nothing is predicted, so
// the content never runs ahead of the fingers and never has to move back.
//
// Event timestamps may carry an unknown, constant offset from MonotonicTime
// (the GTK and WPE ports anchor them at the first event the UI process saw),
// so each event is placed on the local clock at its timestamp plus the
// median delay recently seen between timestamp and arrival.
class TouchpadScrollResampler {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(TouchpadScrollResampler, WEBCORE_EXPORT);
public:
    WEBCORE_EXPORT TouchpadScrollResampler();

    bool isActive() const { return m_active; }

    // Records one event; returns the delta to apply right away. Only the
    // first event of a gesture applies at once, so a drag starts without
    // waiting for a frame.
    WEBCORE_EXPORT FloatSize addEvent(MonotonicTime eventTime, FloatSize delta, MonotonicTime arrivalTime);

    // The delta to apply for the frame drawn at frameTime.
    WEBCORE_EXPORT FloatSize frame(MonotonicTime frameTime);

    // Ends the gesture: returns whatever has not been applied yet.
    WEBCORE_EXPORT FloatSize finish();

    // Received from the touchpad, but not applied yet.
    FloatSize pendingDelta() const { return m_received - m_applied; }

private:
    struct Sample {
        MonotonicTime time;
        FloatSize position;
    };

    Seconds medianDelay() const;
    FloatSize positionAt(MonotonicTime) const;

    bool m_active { false };
    Vector<Sample, 8> m_samples;
    Vector<Seconds, 32> m_delays;
    FloatSize m_received;
    FloatSize m_applied;
};

} // namespace WebCore
