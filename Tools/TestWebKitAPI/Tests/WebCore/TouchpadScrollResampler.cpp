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

#include <WebCore/TouchpadScrollResampler.h>
#include <cmath>
#include <wtf/Vector.h>

namespace TestWebKitAPI {

using namespace WebCore;

// A touchpad at 140 Hz moving the content 2 px per event, delivered with
// jitter, sampled by a 165 Hz display.
static constexpr Seconds eventInterval = Seconds::fromMilliseconds(1000.0 / 140);
static constexpr Seconds frameInterval = Seconds::fromMilliseconds(1000.0 / 165);
static constexpr float pixelsPerEvent = 2;

struct Run {
    Vector<float> steps;
    float received { 0 };
    float applied { 0 };
};

static Run drag(TouchpadScrollResampler& resampler, MonotonicTime start, Seconds duration, Seconds clockOffset = 0_s)
{
    Run run;
    auto nextEvent = start;
    auto nextFrame = start + frameInterval / 2;
    unsigned eventIndex = 0;
    auto end = start + duration;
    while (nextEvent < end || nextFrame < end) {
        if (nextEvent <= nextFrame) {
            // Delivery takes 1 to 5 ms, varying from event to event.
            auto arrival = nextEvent + Seconds::fromMilliseconds(1 + (eventIndex * 7) % 5);
            run.applied += resampler.addEvent(nextEvent + clockOffset, { 0, pixelsPerEvent }, arrival).height();
            run.received += pixelsPerEvent;
            nextEvent += eventInterval;
            ++eventIndex;
        } else {
            auto step = resampler.frame(nextFrame).height();
            run.steps.append(step);
            run.applied += step;
            nextFrame += frameInterval;
        }
    }
    return run;
}

TEST(TouchpadScrollResampler, FirstEventAppliesAtOnce)
{
    TouchpadScrollResampler resampler;
    EXPECT_FALSE(resampler.isActive());
    auto now = MonotonicTime::now();
    auto delta = resampler.addEvent(now, { 0, 5 }, now + 2_ms);
    EXPECT_FLOAT_EQ(5, delta.height());
    EXPECT_TRUE(resampler.isActive());
    EXPECT_FLOAT_EQ(0, resampler.pendingDelta().height());
}

TEST(TouchpadScrollResampler, EveryFrameMoves)
{
    TouchpadScrollResampler resampler;
    auto run = drag(resampler, MonotonicTime::now(), 1_s);

    // Skip the first frames, while the path is being learnt.
    unsigned stillFrames = 0;
    for (size_t i = 3; i < run.steps.size(); ++i) {
        if (!run.steps[i])
            ++stillFrames;
    }
    EXPECT_EQ(0u, stillFrames);

    // Steps are even: about 2 * 140 / 165 px each.
    float expected = pixelsPerEvent * frameInterval.value() / eventInterval.value();
    for (size_t i = 3; i < run.steps.size(); ++i)
        EXPECT_NEAR(expected, run.steps[i], expected * 0.35);
}

TEST(TouchpadScrollResampler, FinishAppliesTheRest)
{
    TouchpadScrollResampler resampler;
    auto run = drag(resampler, MonotonicTime::now(), 500_ms);
    run.applied += resampler.finish().height();
    EXPECT_FLOAT_EQ(run.received, run.applied);
    EXPECT_FALSE(resampler.isActive());
}

TEST(TouchpadScrollResampler, ClockOffsetDoesNotMatter)
{
    // Timestamps 37 ms off MonotonicTime (as when a port anchors them at an
    // arbitrary first event) give the same frames.
    auto start = MonotonicTime::now();
    TouchpadScrollResampler aligned;
    TouchpadScrollResampler offset;
    auto a = drag(aligned, start, 600_ms);
    auto b = drag(offset, start, 600_ms, 37_ms);
    ASSERT_EQ(a.steps.size(), b.steps.size());
    for (size_t i = 0; i < a.steps.size(); ++i)
        EXPECT_NEAR(a.steps[i], b.steps[i], 0.01);
}

TEST(TouchpadScrollResampler, NeverOvershootsOrMovesBack)
{
    TouchpadScrollResampler resampler;
    auto start = MonotonicTime::now();
    auto run = drag(resampler, start, 300_ms);
    EXPECT_LE(run.applied, run.received);
    for (auto step : run.steps)
        EXPECT_GE(step, 0);

    // The fingers rest without lifting: the content settles where they are,
    // within a few frames, and stays there.
    auto frameTime = start + 300_ms;
    for (unsigned i = 0; i < 30; ++i) {
        frameTime += frameInterval;
        auto step = resampler.frame(frameTime).height();
        EXPECT_GE(step, 0);
        run.applied += step;
        if (i > 3)
            EXPECT_FLOAT_EQ(run.received, run.applied);
    }
}

TEST(TouchpadScrollResampler, FollowsAReversal)
{
    TouchpadScrollResampler resampler;
    auto time = MonotonicTime::now();
    float applied = 0;
    for (float delta : { 4, 4, 4, -4, -4, -4, -4 }) {
        applied += resampler.addEvent(time, { 0, delta }, time + 2_ms).height();
        time += eventInterval;
        applied += resampler.frame(time).height();
    }
    applied += resampler.finish().height();
    EXPECT_FLOAT_EQ(-4, applied);
}

TEST(TouchpadScrollResampler, StopsWithoutEndEvent)
{
    TouchpadScrollResampler resampler;
    auto start = MonotonicTime::now();
    auto run = drag(resampler, start, 200_ms);
    run.applied += resampler.frame(start + 400_ms).height();
    EXPECT_FALSE(resampler.isActive());
    EXPECT_FLOAT_EQ(run.received, run.applied);
}

} // namespace TestWebKitAPI
