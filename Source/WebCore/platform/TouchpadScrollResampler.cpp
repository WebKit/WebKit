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
// How far in the past to sample the finger path: about one event interval.
static constexpr Seconds sampleDelay = 7_ms;
// Without new events for this long, stop asking for frames.
static constexpr Seconds idleAfter = 100_ms;

TouchpadScrollResampler::TouchpadScrollResampler() = default;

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
    if (time <= m_samples.first().time)
        return m_samples.first().position;

    for (size_t i = m_samples.size() - 1; i > 0; --i) {
        auto& previous = m_samples[i - 1];
        auto& next = m_samples[i];
        if (time >= next.time)
            return next.position;
        if (time >= previous.time) {
            auto fraction = (time - previous.time) / (next.time - previous.time);
            return previous.position + (next.position - previous.position).scaled(static_cast<float>(fraction));
        }
    }
    return m_samples.last().position;
}

FloatSize TouchpadScrollResampler::frame(MonotonicTime frameTime)
{
    if (!m_active)
        return { };

    if (frameTime - m_samples.last().time > idleAfter)
        return finish();

    auto step = positionAt(frameTime - sampleDelay) - m_applied;
    m_applied += step;
    return step;
}

FloatSize TouchpadScrollResampler::finish()
{
    auto step = pendingDelta();
    m_received = { };
    m_applied = { };
    m_samples.clear();
    m_active = false;
    return step;
}

} // namespace WebCore
