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

#pragma once

#include "IPCSemaphore.h"
#include "StreamServerConnection.h"
#include "WebKitSharedExportMacros.h"
#include <atomic>
#include <wtf/Condition.h>
#include <wtf/Deque.h>
#include <wtf/FunctionDispatcher.h>
#include <wtf/Lock.h>
#include <wtf/Threading.h>
#include <wtf/Vector.h>

namespace IPC {

class WTF_CAPABILITY("is current") StreamConnectionWorkQueue final : public SerialFunctionDispatcher {
public:
    static Ref<StreamConnectionWorkQueue> create(ASCIILiteral name)
    {
        return adoptRef(*new StreamConnectionWorkQueue(name));
    }

    WEBKIT_SHARED_EXPORT StreamConnectionWorkQueue(ASCIILiteral);
    ~StreamConnectionWorkQueue();
    void addStreamConnection(StreamServerConnection&);
    void removeStreamConnection(StreamServerConnection&);
    // Runs all the work dispatched before the work queue stops, including the work dispatched while it is
    // stopping, then the cleanup function. The work dispatched once the cleanup function runs is dropped,
    // except for executor jobs. A work queue that never started has nothing to run, the cleanup function included.
    // A stop that comes after another waits for that one's cleanup function to have run, and does not run its own.
    WEBKIT_SHARED_EXPORT void stopAndWaitForCompletion(NOESCAPE WTF::Function<void()>&& cleanupFunction = nullptr);
    WEBKIT_SHARED_EXPORT void wakeUp();
    Semaphore& wakeUpSemaphore() LIFETIME_BOUND { return m_wakeUpSemaphore; }
    // For a serial executor that runs its jobs on this work queue. Unlike dispatch(), dispatchExecutorJob() never
    // drops a job: a stopped work queue keeps running jobs on its thread for as long as an executor is attached.
    WEBKIT_SHARED_EXPORT void attachExecutor();
    WEBKIT_SHARED_EXPORT void detachExecutor();
    WEBKIT_SHARED_EXPORT void dispatchExecutorJob(WTF::Function<void()>&&);

    // SerialFunctionDispatcher
    WEBKIT_SHARED_EXPORT void dispatch(WTF::Function<void()>&&) final;
    bool isCurrent() const final;

private:
    enum class StopHandoff : uint8_t { Pending, Join, ServingExecutors };

    void startProcessingThread() WTF_REQUIRES_LOCK(m_lock);
    void startExecutorThread() WTF_REQUIRES_LOCK(m_lock);
    void processStreams();
    void serveExecutors();

    ASCIILiteral m_name;

    Semaphore m_wakeUpSemaphore;
    std::atomic<bool> m_shouldQuit { false };

    mutable Lock m_lock;
    bool m_isStopped WTF_GUARDED_BY_LOCK(m_lock) { false };
    RefPtr<Thread> m_processingThread WTF_GUARDED_BY_LOCK(m_lock);
    Deque<Function<void()>> m_functions WTF_GUARDED_BY_LOCK(m_lock);
    WTF::Function<void()> m_cleanupFunction WTF_GUARDED_BY_LOCK(m_lock);
    Vector<Ref<StreamServerConnection>> m_connections WTF_GUARDED_BY_LOCK(m_lock);
    unsigned m_executorCount WTF_GUARDED_BY_LOCK(m_lock) { 0 };
    StopHandoff m_stopHandoff WTF_GUARDED_BY_LOCK(m_lock) { StopHandoff::Pending };
    Condition m_stopCondition;
};

}
