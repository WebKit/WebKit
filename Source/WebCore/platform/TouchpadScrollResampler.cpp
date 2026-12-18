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

#include "config.h"
#include "TouchpadScrollResampler.h"

#include <algorithm>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(TouchpadScrollResampler);

static constexpr size_t maxSamples = 6;
static constexpr size_t maxDelays = 32;
// Past the newest event, stop predicting once the fingers seem to rest.
static constexpr Seconds stoppedAfter = 40_ms;
// No end event came (the gesture was taken elsewhere): settle and stop.
static constexpr Seconds giveUpAfter = 500_ms;

TouchpadScrollResampler::TouchpadScrollResampler()
    : TouchpadScrollResampler(Parameters { })
{
}

TouchpadScrollResampler::TouchpadScrollResampler(Parameters parameters)
    : m_parameters(parameters)
{
}

Seconds TouchpadScrollResampler::medianDelay() const
{
    Vector<Seconds, 32> sorted(m_delays);
    std::ranges::sort(sorted);
    return sorted[sorted.size() / 2];
}

FloatSize TouchpadScrollResampler::addEvent(MonotonicTime eventTime, FloatSize delta, MonotonicTime arrivalTime)
{
    m_delays.append(arrivalTime - eventTime);
    if (m_delays.size() > maxDelays)
        m_delays.removeAt(0, m_delays.size() - maxDelays);
    auto time = eventTime + medianDelay();

    m_received += delta;
    m_lastDelta = delta;

    if (!m_active) {
        m_active = true;
        m_samples.clear();
        m_samples.append({ time, m_received });
        auto step = m_received - m_applied;
        m_applied = m_received;
        return step;
    }

    // Events that share a timestamp (merged by the toolkit, or within the
    // same millisecond) update the newest sample instead of adding one.
    if (time <= m_samples.last().time)
        m_samples.last().position = m_received;
    else
        m_samples.append({ time, m_received });
    if (m_samples.size() > maxSamples)
        m_samples.removeAt(0, m_samples.size() - maxSamples);
    return { };
}

FloatSize TouchpadScrollResampler::positionAt(MonotonicTime time) const
{
    auto& first = m_samples.first();
    auto& last = m_samples.last();
    if (time <= first.time)
        return first.position;

    if (time >= last.time) {
        // Past the newest event: carry on at the recent speed for a short
        // time only, and not at all if the fingers seem to have stopped.
        if (m_samples.size() < 2 || time - last.time > stoppedAfter)
            return last.position;
        auto& from = m_samples[m_samples.size() >= 3 ? m_samples.size() - 3 : 0];
        auto span = last.time - from.time;
        if (span <= 0_s)
            return last.position;
        auto ahead = std::min(time - last.time, m_parameters.maxPrediction);
        return last.position + (last.position - from.position).scaled(static_cast<float>(ahead / span));
    }

    for (size_t i = m_samples.size() - 1; i > 0; --i) {
        auto& a = m_samples[i - 1];
        auto& b = m_samples[i];
        if (time >= a.time) {
            auto fraction = (time - a.time) / (b.time - a.time);
            return a.position + (b.position - a.position).scaled(static_cast<float>(fraction));
        }
    }
    return first.position;
}

FloatSize TouchpadScrollResampler::frame(MonotonicTime frameTime)
{
    if (!m_active || m_samples.isEmpty())
        return { };

    if (frameTime - m_samples.last().time > giveUpAfter)
        return finish();

    auto step = positionAt(frameTime - m_parameters.latency) - m_applied;
    // Never step against the direction the fingers move: a prediction that
    // ran ahead waits for the input to catch up.
    if (step.width() * m_lastDelta.width() < 0)
        step.setWidth(0);
    if (step.height() * m_lastDelta.height() < 0)
        step.setHeight(0);
    m_applied += step;
    return step;
}

FloatSize TouchpadScrollResampler::finish()
{
    auto step = m_received - m_applied;
    m_received = { };
    m_applied = { };
    m_lastDelta = { };
    m_samples.clear();
    m_active = false;
    return step;
}

} // namespace WebCore
