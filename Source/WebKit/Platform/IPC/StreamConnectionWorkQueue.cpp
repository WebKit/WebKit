/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "StreamConnectionWorkQueue.h"

#if USE(FOUNDATION)
#include <wtf/AutodrainedPool.h>
#endif
#include <wtf/Borrow.h>

namespace IPC {

StreamConnectionWorkQueue::StreamConnectionWorkQueue(ASCIILiteral name)
    : m_name(name)
{
}

StreamConnectionWorkQueue::~StreamConnectionWorkQueue()
{
    // `StreamConnectionWorkQueue::stopAndWaitForCompletion()` should be called if anything has been dispatched or listened to.
    ASSERT(!m_processingThread);
    ASSERT(!m_executorCount);
}

void StreamConnectionWorkQueue::dispatch(WTF::Function<void()>&& function)
{
    {
        Locker locker { m_lock };
        // Work dispatched while the work queue is stopping still runs. Work dispatched after it
        // has stopped is dropped.
        if (m_isStopped)
            return;
        m_functions.append(WTF::move(function));
        if (!m_processingThread) {
            startProcessingThread();
            return;
        }
    }
    wakeUp();
}

void StreamConnectionWorkQueue::attachExecutor()
{
    Locker locker { m_lock };
    ++m_executorCount;
}

void StreamConnectionWorkQueue::detachExecutor()
{
    {
        Locker locker { m_lock };
        ASSERT(m_executorCount);
        --m_executorCount;
    }
    // The thread may be waiting for the last executor to detach.
    wakeUp();
}

void StreamConnectionWorkQueue::dispatchExecutorJob(WTF::Function<void()>&& job)
{
    {
        Locker locker { m_lock };
        m_functions.append(WTF::move(job));
        if (!m_processingThread) {
            if (m_isStopped)
                startExecutorThread();
            else
                startProcessingThread();
            return;
        }
    }
    wakeUp();
}

void StreamConnectionWorkQueue::addStreamConnection(StreamServerConnection& connection)
{
    {
        Locker locker { m_lock };
        ASSERT(m_connections.findIf([&connection](StreamServerConnection& other) { return &other == &connection; }) == notFound); // NOLINT
        m_connections.append(connection);
        if (!m_shouldQuit && !m_processingThread) {
            startProcessingThread();
            return;
        }
    }
    wakeUp();
}

void StreamConnectionWorkQueue::removeStreamConnection(StreamServerConnection& connection)
{
    {
        Locker locker { m_lock };
        bool didRemove = m_connections.removeFirstMatching([&connection](StreamServerConnection& other) {
            return &other == &connection;
        });
        ASSERT_UNUSED(didRemove, didRemove);
    }
    wakeUp();
}

void StreamConnectionWorkQueue::stopAndWaitForCompletion(NOESCAPE WTF::Function<void()>&& cleanupFunction)
{
    RefPtr<Thread> processingThread;
    {
        Locker locker { m_lock };
        if (m_shouldQuit) {
            // An earlier stop's cleanup function is the one that runs. Wait for it, as that stop does.
            if (m_stopHandoff == StopHandoff::Pending) {
                // A stop from the work queue's own thread would wait for itself.
                RELEASE_ASSERT(!m_processingThread || Thread::currentSingleton().uid() != m_processingThread->uid());
                while (m_stopHandoff == StopHandoff::Pending)
                    m_stopCondition.wait(m_lock);
            }
            return;
        }
        processingThread = m_processingThread;
        m_shouldQuit = true;
        if (processingThread)
            m_cleanupFunction = WTF::move(cleanupFunction);
        else {
            // Without a thread the cleanup function never runs, so it stays with the caller, and no stop has to wait.
            m_isStopped = true;
            m_stopHandoff = StopHandoff::Join;
        }
    }
    if (!processingThread)
        return;
    // A stop from the work queue's own thread would wait for itself.
    RELEASE_ASSERT(Thread::currentSingleton().uid() != processingThread->uid());
    wakeUp();
    {
        Locker locker { m_lock };
        while (m_stopHandoff == StopHandoff::Pending)
            m_stopCondition.wait(m_lock);
        // A thread that stays to serve executors detaches itself.
        if (m_stopHandoff == StopHandoff::ServingExecutors)
            return;
    }
    processingThread->waitForCompletion();
}

void StreamConnectionWorkQueue::wakeUp()
{
    m_wakeUpSemaphore.signal();
}

void StreamConnectionWorkQueue::startProcessingThread()
{
    SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE auto task = [this]() mutable {
        for (;;) {
            processStreams();
            if (m_shouldQuit) {
                // Run the work dispatched while stopping, including the work that the work dispatches,
                // until there is none left. The cleanup function is the last work to run, executor jobs aside.
                WTF::Function<void()> cleanup = nullptr;
                for (;;) {
                    processStreams();
                    Locker locker { m_lock };
                    if (m_functions.isEmpty()) {
                        m_isStopped = true;
                        cleanup = WTF::move(m_cleanupFunction);
                        break;
                    }
                }
                if (cleanup)
                    cleanup();
                // The stop may return as soon as it learns the outcome below, so what the cleanup function captured goes first.
                cleanup = nullptr;
                RefPtr<StreamConnectionWorkQueue> protectedThis;
                {
                    Locker locker { m_lock };
                    if (m_executorCount || !m_functions.isEmpty()) {
                        protectedThis = this;
                        m_stopHandoff = StopHandoff::ServingExecutors;
                    } else {
                        m_stopHandoff = StopHandoff::Join;
                        m_processingThread = nullptr;
                    }
                    m_stopCondition.notifyAll();
                }
                if (protectedThis) {
                    // No one joins this thread from here on.
                    Thread::currentSingleton().detach();
                    serveExecutors();
                }
                return;
            }
            m_wakeUpSemaphore.wait();
        }
    };
    m_processingThread = Thread::create(m_name, WTF::move(task), ThreadType::Graphics, Thread::QOS::UserInteractive);
}

void StreamConnectionWorkQueue::startExecutorThread()
{
    Ref thread = Thread::create(m_name, [protectedThis = Ref { *this }] {
        protectedThis->serveExecutors();
    }, ThreadType::Graphics, Thread::QOS::UserInteractive);
    thread->detach();
    m_processingThread = WTF::move(thread);
}

void StreamConnectionWorkQueue::serveExecutors()
{
    for (;;) {
#if USE(FOUNDATION)
        AutodrainedPool perIterationPool;
#endif
        Deque<WTF::Function<void()>> jobs;
        {
            Locker locker { m_lock };
            if (m_functions.isEmpty() && !m_executorCount) {
                m_processingThread = nullptr;
                return;
            }
            jobs.swap(m_functions);
        }
        if (jobs.isEmpty()) {
            m_wakeUpSemaphore.wait();
            continue;
        }
        for (auto& job : jobs)
            WTF::move(job)();
    }
}

void StreamConnectionWorkQueue::processStreams()
{
    constexpr size_t defaultMessageLimit = 1000;
    bool hasMoreToProcess = false;
    do {
#if USE(FOUNDATION)
        AutodrainedPool perProcessingIterationPool;
#endif
        Deque<WTF::Function<void()>> functions;
        Vector<Ref<StreamServerConnection>> connections;
        {
            Locker locker { m_lock };
            functions.swap(m_functions);
            connections = m_connections;
        }
        for (auto& function : functions)
            WTF::move(function)();

        hasMoreToProcess = false;
        for (auto& connection : borrow(connections))
            hasMoreToProcess |= connection->dispatchStreamMessages(defaultMessageLimit) == StreamServerConnection::HasMoreMessages;
    } while (hasMoreToProcess);
}

bool StreamConnectionWorkQueue::isCurrent() const
{
    Locker locker { m_lock };
    return m_processingThread ? m_processingThread->uid() == Thread::currentSingleton().uid() : false;
}

}
