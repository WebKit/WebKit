/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/HelperThreadPool.h>
#include <JavaScriptCore/InitializeThreading.h>
#include <atomic>
#include <wtf/Function.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Threading.h>

namespace TestWebKitAPI {

using JSC::HelperThreadClass;
using JSC::HelperThreadClient;
using JSC::HelperThreadIdleClient;
using JSC::HelperThreadPool;

namespace {

constexpr Seconds timeout = 10_s;

template<typename Predicate>
bool waitUntil(const Predicate& predicate)
{
    MonotonicTime deadline = MonotonicTime::now() + timeout;
    while (!predicate()) {
        if (MonotonicTime::now() > deadline)
            return false;
        WTF::sleep(1_ms);
    }
    return true;
}

HelperThreadPool::Statistics statistics() { return HelperThreadPool::singleton().statistics(); }

// Wait for workers that just finished a task to complete their trailing poll and go to sleep.
bool waitForQuiescentPool()
{
    if (!waitUntil([] { auto current = statistics(); return !current.running && !current.idle.running; }))
        return false;
    WTF::sleep(50_ms);
    return true;
}

class RegularClient final : public HelperThreadClient {
public:
    RegularClient()
    {
        HelperThreadPool::singleton().registerClient(*this, HelperThreadClass::JIT, 1);
    }

    ~RegularClient()
    {
        HelperThreadPool::singleton().unregisterClient(*this);
    }

    bool postAndWait()
    {
        unsigned target = m_tasks.load() + 1;
        HelperThreadPool::singleton().setDemand(*this, 1);
        return waitUntil([&] { return m_tasks.load() >= target; });
    }

    TaskResult runOneTask() final
    {
        HelperThreadPool::singleton().setDemand(*this, 0);
        m_lastThreadUID = Thread::currentSingleton().uid();
        m_tasks++;
        return TaskResult::Ran;
    }

    std::atomic<unsigned> m_tasks { 0 };
    std::atomic<uint32_t> m_lastThreadUID { 0 };
};

class IdleClient final : public HelperThreadIdleClient {
public:
    enum class Mode : uint8_t {
        Units,
        UntilYield,
    };

    explicit IdleClient(Mode mode, unsigned maxConcurrency = 1)
        : m_mode(mode)
    {
        HelperThreadPool::singleton().registerIdleClient(*this, maxConcurrency);
    }

    ~IdleClient()
    {
        m_stop = true;
        HelperThreadPool::singleton().unregisterIdleClient(*this);
    }

    void noteWork()
    {
        HelperThreadPool::singleton().noteIdleWorkAvailable(*this);
    }

    TaskResult runIdleTask() final
    {
        m_lastThreadUID = Thread::currentSingleton().uid();
        m_runningCount++;
        m_isRunning = true;
        m_runs++;
        auto result = runIdleTaskImpl();
        if (!--m_runningCount)
            m_isRunning = false;
        return result;
    }

    Mode m_mode;
    std::atomic<unsigned> m_units { 0 };
    std::atomic<unsigned> m_unitsDone { 0 };
    std::atomic<unsigned> m_runs { 0 };
    std::atomic<unsigned> m_yields { 0 };
    std::atomic<unsigned> m_runningCount { 0 };
    std::atomic<bool> m_isRunning { false };
    std::atomic<bool> m_stop { false };
    std::atomic<uint32_t> m_lastThreadUID { 0 };
    Function<void()> m_onFirstRun;

private:
    TaskResult runIdleTaskImpl()
    {
        if (m_onFirstRun) {
            auto onFirstRun = std::exchange(m_onFirstRun, nullptr);
            onFirstRun();
            return TaskResult::Done;
        }

        switch (m_mode) {
        case Mode::Units:
            while (m_units.load()) {
                m_units--;
                m_unitsDone++;
                if (shouldYield())
                    return TaskResult::MoreWork;
            }
            return TaskResult::Done;
        case Mode::UntilYield:
            while (!m_stop.load()) {
                if (shouldYield()) {
                    m_yields++;
                    return TaskResult::MoreWork;
                }
                WTF::sleep(10_us);
            }
            return TaskResult::Done;
        }
        RELEASE_ASSERT_NOT_REACHED();
    }
};

class LatchRegularClient final : public HelperThreadClient {
public:
    explicit LatchRegularClient(unsigned maxConcurrency = 1)
    {
        HelperThreadPool::singleton().registerClient(*this, HelperThreadClass::JIT, maxConcurrency);
    }

    ~LatchRegularClient()
    {
        m_release = true;
        HelperThreadPool::singleton().unregisterClient(*this);
    }

    TaskResult runOneTask() final
    {
        m_runningCount++;
        m_isRunning = true;
        while (!m_release.load())
            WTF::sleep(10_us);
        HelperThreadPool::singleton().setDemand(*this, 0);
        if (!--m_runningCount)
            m_isRunning = false;
        return TaskResult::Ran;
    }

    std::atomic<unsigned> m_runningCount { 0 };
    std::atomic<bool> m_isRunning { false };
    std::atomic<bool> m_release { false };
};

class SweepClient final : public HelperThreadClient {
public:
    SweepClient()
    {
        HelperThreadPool::singleton().registerClient(*this, HelperThreadClass::Sweep, 1);
    }

    ~SweepClient()
    {
        m_stop = true;
        HelperThreadPool::singleton().unregisterClient(*this);
    }

    TaskResult runOneTask() final
    {
        m_isRunning = true;
        m_runs++;
        while (!m_stop.load()) {
            if (HelperThreadPool::singleton().shouldYieldSweep()) {
                m_yields++;
                m_isRunning = false;
                return TaskResult::Ran;
            }
            WTF::sleep(10_us);
        }
        HelperThreadPool::singleton().setDemand(*this, 0);
        m_isRunning = false;
        return TaskResult::Ran;
    }

    std::atomic<unsigned> m_runs { 0 };
    std::atomic<unsigned> m_yields { 0 };
    std::atomic<bool> m_isRunning { false };
    std::atomic<bool> m_stop { false };
};

} // anonymous namespace

class JavaScriptCore_HelperThreadPool : public testing::Test {
protected:
    void SetUp() final
    {
        WTF::initializeMainThread();
        JSC::initialize();
        ASSERT_TRUE(waitForQuiescentPool());
    }
};

TEST_F(JavaScriptCore_HelperThreadPool, IdleWorkDoesNotStartThreads)
{
    IdleClient idle(IdleClient::Mode::Units);
    unsigned liveThreadsBefore = statistics().liveThreads;

    idle.m_units = 10;
    idle.noteWork();
    WTF::sleep(100_ms);

    if (!liveThreadsBefore)
        EXPECT_EQ(idle.m_runs.load(), 0U);
    EXPECT_LE(statistics().liveThreads, liveThreadsBefore);
}

TEST_F(JavaScriptCore_HelperThreadPool, IdleWorkRunsAfterRegularWork)
{
    RegularClient regular;
    IdleClient idle(IdleClient::Mode::Units);

    idle.m_units = 10;
    idle.noteWork();
    ASSERT_TRUE(regular.postAndWait());

    EXPECT_TRUE(waitUntil([&] { return idle.m_unitsDone.load() == 10; }));
    EXPECT_TRUE(waitUntil([&] { return !idle.m_isRunning.load(); }));
}

TEST_F(JavaScriptCore_HelperThreadPool, IdleDoneIsSticky)
{
    RegularClient regular;
    IdleClient idle(IdleClient::Mode::Units);

    idle.m_units = 1;
    idle.noteWork();
    ASSERT_TRUE(regular.postAndWait());
    ASSERT_TRUE(waitUntil([&] { return idle.m_unitsDone.load() == 1 && !idle.m_isRunning.load(); }));
    unsigned runs = idle.m_runs.load();

    for (unsigned i = 0; i < 5; ++i)
        ASSERT_TRUE(regular.postAndWait());
    WTF::sleep(50_ms);
    EXPECT_EQ(idle.m_runs.load(), runs);
}

TEST_F(JavaScriptCore_HelperThreadPool, IdleWorkNotedWhileTaskRunsIsNotLost)
{
    RegularClient regular;
    IdleClient idle(IdleClient::Mode::Units);

    idle.m_onFirstRun = [&] {
        idle.m_units = 3;
        idle.noteWork();
    };
    idle.noteWork();
    ASSERT_TRUE(regular.postAndWait());

    EXPECT_TRUE(waitUntil([&] { return idle.m_unitsDone.load() == 3; }));
    EXPECT_GE(idle.m_runs.load(), 2U);
}

TEST_F(JavaScriptCore_HelperThreadPool, RegularWorkPreemptsIdleTask)
{
    RegularClient kick;
    RegularClient regular;
    IdleClient idle(IdleClient::Mode::UntilYield);

    idle.noteWork();
    ASSERT_TRUE(kick.postAndWait());
    ASSERT_TRUE(waitUntil([&] { return idle.m_isRunning.load(); }));

    // Occupy any other live sleeping workers so regular work cannot wake a sleeper instead of preempting idle.
    unsigned liveThreadsBefore = statistics().liveThreads;
    unsigned sleepers = liveThreadsBefore > 1 ? liveThreadsBefore - 1 : 0;
    unsigned latchCount = std::min(sleepers, statistics().capacity > 1 ? statistics().capacity - 1 : 0);
    LatchRegularClient blockers(std::max(latchCount, 1U));
    if (latchCount) {
        HelperThreadPool::singleton().setDemand(blockers, latchCount);
        ASSERT_TRUE(waitUntil([&] { return blockers.m_runningCount.load() == latchCount; }));
    }

    if (statistics().liveThreads == latchCount + 1 && idle.m_isRunning.load()) {
        unsigned liveBeforeRegular = statistics().liveThreads;
        unsigned yieldsBefore = idle.m_yields.load();
        uint32_t idleThreadUID = idle.m_lastThreadUID.load();
        ASSERT_TRUE(regular.postAndWait());
        EXPECT_GT(idle.m_yields.load(), yieldsBefore);
        EXPECT_EQ(regular.m_lastThreadUID.load(), idleThreadUID);
        EXPECT_LE(statistics().liveThreads, liveBeforeRegular);
    }

    blockers.m_release = true;
}

TEST_F(JavaScriptCore_HelperThreadPool, UnregisterWaitsForRunningIdleTask)
{
    RegularClient kick;
    IdleClient idle(IdleClient::Mode::UntilYield);

    idle.noteWork();
    ASSERT_TRUE(kick.postAndWait());
    ASSERT_TRUE(waitUntil([&] { return idle.m_isRunning.load(); }));

    HelperThreadPool::singleton().unregisterIdleClient(idle);
    EXPECT_FALSE(idle.m_isRunning.load());
    EXPECT_GE(idle.m_yields.load(), 1U);

    HelperThreadPool::singleton().registerIdleClient(idle, 1);
}

TEST_F(JavaScriptCore_HelperThreadPool, WakeOneSleepingWorker)
{
    RegularClient regular;
    IdleClient idle(IdleClient::Mode::Units);

    ASSERT_TRUE(regular.postAndWait());
    ASSERT_TRUE(waitForQuiescentPool());

    auto before = statistics();
    ASSERT_GE(before.liveThreads, 1U);

    idle.m_units = 5;
    idle.noteWork();
    EXPECT_TRUE(waitUntil([&] { return idle.m_unitsDone.load() == 5; }));

    auto after = statistics();
    EXPECT_EQ(after.idle.wakes, before.idle.wakes + 1);
    EXPECT_LE(after.liveThreads, before.liveThreads);
}

TEST_F(JavaScriptCore_HelperThreadPool, RegularWorkWakesSleepingWorkerInsteadOfWaitingForIdleTask)
{
    auto initial = statistics();
    if (initial.capacity < 2 || initial.idleCapacity < 1)
        return;

    {
        LatchRegularClient first;
        LatchRegularClient second;
        HelperThreadPool::singleton().setDemand(first, 1);
        HelperThreadPool::singleton().setDemand(second, 1);
        ASSERT_TRUE(waitUntil([&] { return first.m_isRunning.load() && second.m_isRunning.load(); }));
        first.m_release = true;
        second.m_release = true;
    }
    ASSERT_TRUE(waitForQuiescentPool());
    ASSERT_GE(statistics().liveThreads, 2U);

    std::atomic<bool> releaseIdle { false };
    IdleClient idle(IdleClient::Mode::Units);
    idle.m_onFirstRun = [&] {
        while (!releaseIdle.load() && !idle.m_stop.load())
            WTF::sleep(10_us);
    };
    idle.noteWork();
    ASSERT_TRUE(waitUntil([&] { return idle.m_isRunning.load(); }));

    unsigned liveThreadsBefore = statistics().liveThreads;
    uint32_t idleThreadUID = idle.m_lastThreadUID.load();

    RegularClient regular;
    EXPECT_TRUE(regular.postAndWait());
    EXPECT_TRUE(idle.m_isRunning.load());
    EXPECT_NE(regular.m_lastThreadUID.load(), idleThreadUID);
    EXPECT_LE(statistics().liveThreads, liveThreadsBefore);

    releaseIdle = true;
    EXPECT_TRUE(waitUntil([&] { return !idle.m_isRunning.load(); }));
}

TEST_F(JavaScriptCore_HelperThreadPool, SweepWorkYieldsWhenEnteredVMsExhaustIdleCapacity)
{
    if (statistics().idleCapacity < 1)
        return;

    SweepClient sweep;
    HelperThreadPool::singleton().setDemand(sweep, 1);
    ASSERT_TRUE(waitUntil([&] { return sweep.m_isRunning.load(); }));

    unsigned enteredVMs = statistics().capacity + 1;
    for (unsigned i = 0; i < enteredVMs; ++i)
        HelperThreadPool::didEnterVM();
    EXPECT_EQ(statistics().idleCapacity, 0U);

    EXPECT_TRUE(waitUntil([&] { return sweep.m_yields.load() >= 1 && !sweep.m_isRunning.load(); }));

    for (unsigned i = 0; i < enteredVMs; ++i)
        HelperThreadPool::didExitVM();

    EXPECT_TRUE(waitUntil([&] { return sweep.m_runs.load() >= 2 && sweep.m_isRunning.load(); }));
    sweep.m_stop = true;
    EXPECT_TRUE(waitUntil([&] { return !sweep.m_isRunning.load(); }));
}

TEST_F(JavaScriptCore_HelperThreadPool, SweepUnregisterYieldsEvenWhenRegularWorkCompletes)
{
    if (statistics().idleCapacity < 1)
        return;

    SweepClient sweep;
    HelperThreadPool::singleton().setDemand(sweep, 1);
    ASSERT_TRUE(waitUntil([&] { return sweep.m_isRunning.load(); }));

    // Unregister without setting m_stop so Sweep must exit via shouldYieldSweep(), while concurrent
    // regular work finishes and invokes wakeWorkers().
    std::atomic<bool> stopRegular { false };
    RegularClient regular;
    auto regularThread = Thread::create("SweepUnregisterHelper"_s, [&] {
        while (!stopRegular.load())
            regular.postAndWait();
    });

    HelperThreadPool::singleton().unregisterClient(sweep);
    stopRegular = true;
    regularThread->waitForCompletion();

    EXPECT_FALSE(sweep.m_isRunning.load());
    EXPECT_GE(sweep.m_yields.load(), 1U);

    HelperThreadPool::singleton().registerClient(sweep, HelperThreadClass::Sweep, 1);
}

TEST_F(JavaScriptCore_HelperThreadPool, IdleWorkYieldsWhenEnteredVMsExhaustIdleCapacity)
{
    if (statistics().idleCapacity < 1)
        return;

    RegularClient kick;
    IdleClient idle(IdleClient::Mode::UntilYield);

    idle.noteWork();
    ASSERT_TRUE(kick.postAndWait());
    ASSERT_TRUE(waitUntil([&] { return idle.m_isRunning.load(); }));

    unsigned enteredVMs = statistics().capacity + 1;
    for (unsigned i = 0; i < enteredVMs; ++i)
        HelperThreadPool::didEnterVM();

    EXPECT_TRUE(waitUntil([&] { return idle.m_yields.load() >= 1 && !idle.m_isRunning.load(); }));

    for (unsigned i = 0; i < enteredVMs; ++i)
        HelperThreadPool::didExitVM();
}

TEST_F(JavaScriptCore_HelperThreadPool, IdleClientMaxConcurrencyMoreWorkBeforeDoneIsNotLost)
{
    if (statistics().idleCapacity < 2)
        return;

    // Ensure two sleeping workers are available to pick up the two concurrent idle tasks.
    {
        LatchRegularClient first;
        LatchRegularClient second;
        HelperThreadPool::singleton().setDemand(first, 1);
        HelperThreadPool::singleton().setDemand(second, 1);
        ASSERT_TRUE(waitUntil([&] { return first.m_isRunning.load() && second.m_isRunning.load(); }));
        first.m_release = true;
        second.m_release = true;
    }
    ASSERT_TRUE(waitForQuiescentPool());

    class ConcurrentIdleClient final : public HelperThreadIdleClient {
    public:
        ConcurrentIdleClient() { HelperThreadPool::singleton().registerIdleClient(*this, 2); }
        ~ConcurrentIdleClient()
        {
            m_releaseSecond = true;
            HelperThreadPool::singleton().unregisterIdleClient(*this);
        }

        TaskResult runIdleTask() final
        {
            unsigned id = m_runs++;
            if (!id) {
                while (m_runs.load() < 2 && !shouldYield())
                    WTF::sleep(10_us);
                m_firstReturned = true;
                return TaskResult::MoreWork;
            }
            if (id == 1) {
                while (!m_firstReturned.load() && !m_releaseSecond.load() && !shouldYield())
                    WTF::sleep(10_us);
                WTF::sleep(5_ms);
                return TaskResult::Done;
            }
            return TaskResult::Done;
        }

        std::atomic<unsigned> m_runs { 0 };
        std::atomic<bool> m_firstReturned { false };
        std::atomic<bool> m_releaseSecond { false };
    };

    ConcurrentIdleClient client;
    {
        LatchRegularClient first;
        LatchRegularClient second;
        HelperThreadPool::singleton().setDemand(first, 1);
        HelperThreadPool::singleton().setDemand(second, 1);
        ASSERT_TRUE(waitUntil([&] { return first.m_isRunning.load() && second.m_isRunning.load(); }));
        HelperThreadPool::singleton().noteIdleWorkAvailable(client);
        first.m_release = true;
        second.m_release = true;
    }
    EXPECT_TRUE(waitUntil([&] { return client.m_runs.load() >= 3; }));
    client.m_releaseSecond = true;
}

TEST_F(JavaScriptCore_HelperThreadPool, MultipleIdleClientsShareWork)
{
    RegularClient regular;
    IdleClient first(IdleClient::Mode::Units);
    IdleClient second(IdleClient::Mode::Units);

    first.m_units = 5;
    second.m_units = 5;
    first.noteWork();
    second.noteWork();
    ASSERT_TRUE(regular.postAndWait());

    EXPECT_TRUE(waitUntil([&] { return first.m_unitsDone.load() == 5 && second.m_unitsDone.load() == 5; }));
}

} // namespace TestWebKitAPI
