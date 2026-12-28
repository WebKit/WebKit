/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#include "IPCTestUtilities.h"
#include "StreamConnectionWorkQueue.h"
#include "Helpers/Test.h"
#include <wtf/MonotonicTime.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/Threading.h>
#include <wtf/threads/BinarySemaphore.h>

namespace TestWebKitAPI {

namespace {

class SetOnDestruction {
public:
    explicit SetOnDestruction(bool& flag)
        : m_flag(&flag)
    {
    }

    SetOnDestruction(SetOnDestruction&& other)
        : m_flag(std::exchange(other.m_flag, nullptr))
    {
    }

    ~SetOnDestruction()
    {
        if (m_flag)
            *m_flag = true;
    }

private:
    bool* m_flag;
};

// Called on the work queue as the only work dispatched so far. Returns once stopAndWaitForCompletion()
// has been called: it wakes up the work queue only after it has marked the work queue as stopping.
void waitUntilStopping(IPC::StreamConnectionWorkQueue& queue)
{
    EXPECT_TRUE(queue.wakeUpSemaphore().wait());
}

}

class StreamConnectionWorkQueueTest : public ::testing::Test {
public:
    void SetUp() override
    {
        WTF::initializeMainThread();
    }
};

TEST_F(StreamConnectionWorkQueueTest, IsCurrentAtStopNoCrash)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    for (int i = 0; i < 10000; ++i) {
        queue->dispatch([&] {
            assertIsCurrent(queue);
        });
    }
    queue->stopAndWaitForCompletion();
}

TEST_F(StreamConnectionWorkQueueTest, WorkDispatchedWhileStoppingRuns)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    Vector<int> order;
    queue->dispatch([&] {
        waitUntilStopping(queue);
        order.append(1);
        queue->dispatch([&] {
            order.append(2);
            queue->dispatch([&] {
                order.append(3);
            });
        });
    });
    queue->stopAndWaitForCompletion([&] {
        assertIsCurrent(queue);
        order.append(4);
    });
    EXPECT_EQ(order, (Vector<int> { 1, 2, 3, 4 }));
}

TEST_F(StreamConnectionWorkQueueTest, WorkDispatchedFromOtherThreadWhileStoppingRuns)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    Vector<int> order;
    RefPtr<Thread> otherThread;
    queue->dispatch([&] {
        waitUntilStopping(queue);
        order.append(1);
        BinarySemaphore didDispatch;
        otherThread = Thread::create("StreamConnectionWorkQueueTest other thread"_s, [&] {
            queue->dispatch([&] {
                order.append(2);
            });
            didDispatch.signal();
        });
        didDispatch.wait();
    });
    queue->stopAndWaitForCompletion([&] {
        order.append(3);
    });
    otherThread->waitForCompletion();
    EXPECT_EQ(order, (Vector<int> { 1, 2, 3 }));
}

TEST_F(StreamConnectionWorkQueueTest, WorkDispatchedByCleanupFunctionIsDropped)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    bool didRun = false;
    bool wasDestroyed = false;
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion([&] {
        queue->dispatch([&didRun, setOnDestruction = SetOnDestruction { wasDestroyed }] {
            didRun = true;
        });
    });
    EXPECT_FALSE(didRun);
    EXPECT_TRUE(wasDestroyed);
}

TEST_F(StreamConnectionWorkQueueTest, WorkDispatchedAfterStopIsDropped)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion();
    bool didRun = false;
    bool wasDestroyed = false;
    queue->dispatch([&didRun, setOnDestruction = SetOnDestruction { wasDestroyed }] {
        didRun = true;
    });
    EXPECT_FALSE(didRun);
    EXPECT_TRUE(wasDestroyed);
}

TEST_F(StreamConnectionWorkQueueTest, WorkDispatchedAfterStopWithoutWorkIsDropped)
{
    // The work queue destructor asserts that no processing thread was started after the stop.
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->stopAndWaitForCompletion();
    bool didRun = false;
    bool wasDestroyed = false;
    queue->dispatch([&didRun, setOnDestruction = SetOnDestruction { wasDestroyed }] {
        didRun = true;
    });
    EXPECT_FALSE(didRun);
    EXPECT_TRUE(wasDestroyed);
}

static constexpr Seconds executorJobTimeout = 10_s;

// A thread that still serves executors holds a reference to the work queue. Waiting keeps what it does last inside the test.
static void waitUntilOnlyReference(IPC::StreamConnectionWorkQueue& queue)
{
    auto deadline = MonotonicTime::now() + executorJobTimeout;
    while (!queue.hasOneRef() && MonotonicTime::now() < deadline)
        Thread::yield();
    EXPECT_TRUE(queue.hasOneRef());
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobsRunInOrderWithDispatchedWork)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    Vector<int> order;
    queue->dispatch([&] {
        order.append(1);
    });
    queue->dispatchExecutorJob([&] {
        EXPECT_TRUE(queue->isCurrent());
        order.append(2);
    });
    queue->dispatch([&] {
        order.append(3);
    });
    queue->stopAndWaitForCompletion();
    EXPECT_EQ(order, (Vector<int> { 1, 2, 3 }));
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobDispatchedAfterStopRunsOnTheSameThread)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    // Holding both threads keeps their addresses distinct if they are different threads.
    RefPtr<Thread> threadBeforeStop;
    queue->dispatch([&] {
        threadBeforeStop = &Thread::currentSingleton();
    });
    bool didCleanUp = false;
    queue->stopAndWaitForCompletion([&] {
        didCleanUp = true;
    });
    // The stop returned although an executor is still attached.
    EXPECT_TRUE(didCleanUp);

    RefPtr<Thread> threadAfterStop;
    BinarySemaphore didRun;
    queue->dispatchExecutorJob([&] {
        EXPECT_TRUE(queue->isCurrent());
        threadAfterStop = &Thread::currentSingleton();
        didRun.signal();
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));
    EXPECT_EQ(threadBeforeStop.get(), threadAfterStop.get());
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobDispatchedByCleanupFunctionRuns)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    Vector<int> order;
    BinarySemaphore didRun;
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion([&] {
        queue->dispatchExecutorJob([&] {
            order.append(2);
            didRun.signal();
        });
        order.append(1);
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));
    EXPECT_EQ(order, (Vector<int> { 1, 2 }));
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, CleanupFunctionIsDestroyedBeforeStopReturnsWhileExecutorIsAttached)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    queue->dispatch([] { });
    bool wasDestroyed = false;
    queue->stopAndWaitForCompletion([setOnDestruction = SetOnDestruction { wasDestroyed }] { });
    EXPECT_TRUE(wasDestroyed);
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, WorkDispatchedAfterStopIsDroppedWhileExecutorIsAttached)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion();
    bool didRun = false;
    bool wasDestroyed = false;
    queue->dispatch([&didRun, setOnDestruction = SetOnDestruction { wasDestroyed }] {
        didRun = true;
    });
    EXPECT_FALSE(didRun);
    EXPECT_TRUE(wasDestroyed);
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobRunsOnWorkQueueStoppedBeforeItStarted)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->stopAndWaitForCompletion();
    queue->attachExecutor();
    BinarySemaphore didRun;
    queue->dispatchExecutorJob([&] {
        EXPECT_TRUE(queue->isCurrent());
        didRun.signal();
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobRunsAfterLastExecutorDetached)
{
    // The thread that served the executor is exiting or has exited. Either way the job runs.
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion();
    queue->detachExecutor();
    BinarySemaphore didRun;
    queue->dispatchExecutorJob([&] {
        EXPECT_TRUE(queue->isCurrent());
        didRun.signal();
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, WorkQueueIsDestroyedOnceLastExecutorDetaches)
{
    ThreadSafeWeakPtr<IPC::StreamConnectionWorkQueue> weakQueue;
    {
        auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
        weakQueue = queue.get();
        queue->attachExecutor();
        queue->dispatch([] { });
        queue->stopAndWaitForCompletion();
        queue->detachExecutor();
    }
    // The thread holds the last reference until it exits.
    auto deadline = MonotonicTime::now() + executorJobTimeout;
    while (weakQueue.get() && MonotonicTime::now() < deadline)
        Thread::yield();
    EXPECT_FALSE(weakQueue.get());
}

TEST_F(StreamConnectionWorkQueueTest, CleanupFunctionOfWorkQueueThatNeverStartedIsDestroyedBeforeStopReturns)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    bool didRun = false;
    bool wasDestroyed = false;
    queue->stopAndWaitForCompletion([&didRun, setOnDestruction = SetOnDestruction { wasDestroyed }] {
        didRun = true;
    });
    EXPECT_FALSE(didRun);
    EXPECT_TRUE(wasDestroyed);
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobDispatchedByCleanupFunctionRunsWithoutExecutor)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    BinarySemaphore didRun;
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion([&] {
        queue->dispatchExecutorJob([&] {
            EXPECT_TRUE(queue->isCurrent());
            didRun.signal();
        });
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobRunsAfterStopJoinedTheThread)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion();
    BinarySemaphore didRun;
    queue->dispatchExecutorJob([&] {
        EXPECT_TRUE(queue->isCurrent());
        didRun.signal();
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, ExecutorJobRunsAfterServingThreadExited)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion();
    queue->detachExecutor();
    // The serving thread drops its reference to the work queue as it exits.
    waitUntilOnlyReference(queue);

    BinarySemaphore didRun;
    queue->dispatchExecutorJob([&] {
        EXPECT_TRUE(queue->isCurrent());
        didRun.signal();
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, StopAgainWhileServingExecutorsReturns)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->attachExecutor();
    queue->dispatch([] { });
    queue->stopAndWaitForCompletion();
    bool didRun = false;
    bool wasDestroyed = false;
    queue->stopAndWaitForCompletion([&didRun, setOnDestruction = SetOnDestruction { wasDestroyed }] {
        didRun = true;
    });
    EXPECT_FALSE(didRun);
    EXPECT_TRUE(wasDestroyed);
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, StopAgainAfterStoppedWorkQueueStartedAThreadReturns)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->stopAndWaitForCompletion();
    queue->attachExecutor();
    BinarySemaphore didRun;
    queue->dispatchExecutorJob([&] {
        didRun.signal();
    });
    EXPECT_TRUE(didRun.waitFor(executorJobTimeout));

    // On another thread, so that a stop that waits forever fails the test and does not hang it.
    BinarySemaphore didStop;
    Ref stopper = Thread::create("StreamConnectionWorkQueueTest stopper"_s, [queue, &didStop] {
        queue->stopAndWaitForCompletion();
        didStop.signal();
    });
    bool didStopReturn = didStop.waitFor(executorJobTimeout);
    EXPECT_TRUE(didStopReturn);
    if (didStopReturn)
        stopper->waitForCompletion();
    else
        stopper->detach();
    queue->detachExecutor();
    waitUntilOnlyReference(queue);
}

TEST_F(StreamConnectionWorkQueueTest, ThreadStartedForExecutorJobKeepsStoppedWorkQueueAlive)
{
    RefPtr queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    ThreadSafeWeakPtr<IPC::StreamConnectionWorkQueue> weakQueue { *queue };
    queue->stopAndWaitForCompletion();
    BinarySemaphore didStart;
    BinarySemaphore mayFinish;
    queue->dispatchExecutorJob([&] {
        didStart.signal();
        mayFinish.wait();
    });
    bool didJobStart = didStart.waitFor(executorJobTimeout);
    EXPECT_TRUE(didJobStart);
    if (!didJobStart)
        return;

    queue = nullptr;
    // The thread that runs the job keeps the work queue alive.
    EXPECT_TRUE(weakQueue.get());
    mayFinish.signal();
    auto deadline = MonotonicTime::now() + executorJobTimeout;
    while (weakQueue.get() && MonotonicTime::now() < deadline)
        Thread::yield();
    EXPECT_FALSE(weakQueue.get());
}

TEST_F(StreamConnectionWorkQueueTest, StopDuringCleanupFunctionOfAnotherStopWaitsForIt)
{
    auto queue = IPC::StreamConnectionWorkQueue::create("StreamConnectionWorkQueueTest work queue"_s);
    queue->dispatch([] { });

    BinarySemaphore cleanupStarted;
    BinarySemaphore finishCleanup;
    BinarySemaphore firstStopReturned;
    // Capturing the work queue keeps it alive for a stopper that a failure leaves running.
    Ref firstStopper = Thread::create("StreamConnectionWorkQueueTest first stopper"_s, [queue, &cleanupStarted, &finishCleanup, &firstStopReturned] {
        queue->stopAndWaitForCompletion([&cleanupStarted, &finishCleanup] {
            cleanupStarted.signal();
            finishCleanup.wait();
        });
        firstStopReturned.signal();
    });
    bool didCleanupStart = cleanupStarted.waitFor(executorJobTimeout);
    EXPECT_TRUE(didCleanupStart);
    if (!didCleanupStart) {
        // A cleanup function that starts late must not wait forever.
        finishCleanup.signal();
        if (firstStopReturned.waitFor(executorJobTimeout))
            firstStopper->waitForCompletion();
        else
            firstStopper->detach();
        return;
    }

    bool didSecondCleanupRun = false;
    bool wasSecondCleanupDestroyed = false;
    BinarySemaphore secondStopReturned;
    Ref secondStopper = Thread::create("StreamConnectionWorkQueueTest second stopper"_s, [queue, &didSecondCleanupRun, &wasSecondCleanupDestroyed, &secondStopReturned] {
        queue->stopAndWaitForCompletion([&didSecondCleanupRun, setOnDestruction = SetOnDestruction { wasSecondCleanupDestroyed }] {
            didSecondCleanupRun = true;
        });
        secondStopReturned.signal();
    });
    // The first stop's cleanup function is still running, so the second stop must not have returned.
    bool didSecondStopReturnEarly = secondStopReturned.waitFor(100_ms);
    EXPECT_FALSE(didSecondStopReturnEarly);

    finishCleanup.signal();
    bool didFirstStopReturn = firstStopReturned.waitFor(executorJobTimeout);
    bool didSecondStopReturn = didSecondStopReturnEarly || secondStopReturned.waitFor(executorJobTimeout);
    EXPECT_TRUE(didFirstStopReturn);
    EXPECT_TRUE(didSecondStopReturn);
    if (didFirstStopReturn)
        firstStopper->waitForCompletion();
    else
        firstStopper->detach();
    if (didSecondStopReturn)
        secondStopper->waitForCompletion();
    else
        secondStopper->detach();
    EXPECT_FALSE(didSecondCleanupRun);
    EXPECT_TRUE(wasSecondCleanupDestroyed);
}

}
