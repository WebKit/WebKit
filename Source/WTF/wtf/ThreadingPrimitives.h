/*
 * Copyright (C) 2007, 2008, 2010 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Justin Haygood (jhaygood@reaktix.com)
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

#pragma once

#include <bmalloc/pas_condition.h>
#include <bmalloc/pas_lock.h>
#include <limits.h>
#include <wtf/FastMalloc.h>
#include <wtf/Locker.h>
#include <wtf/Noncopyable.h>
#include <wtf/ThreadSafetyAnalysis.h>
#include <wtf/ThreadSanitizerSupport.h>
#include <wtf/TimeWithDynamicClockType.h>

#if OS(WINDOWS)
#include <windows.h>
#endif

#if USE(PTHREADS)
#include <pthread.h>
#if !defined(PTHREAD_KEYS_MAX)
// PTHREAD_KEYS_MAX is not defined in bionic nor in Hurd, so explicitly define it here.
#define PTHREAD_KEYS_MAX 1024
#endif
#endif

namespace WTF {

using ThreadFunction = void (*)(void* argument);

#if USE(PTHREADS)
using PlatformThreadHandle = pthread_t;
using ThreadSpecificKey = pthread_key_t;
#if OS(LINUX)
using ThreadIdentifier = pid_t;
#endif
#elif OS(WINDOWS)
using ThreadIdentifier = uint32_t;
using PlatformThreadHandle = HANDLE;
using ThreadSpecificKey = DWORD;
#else
#error "Not supported platform"
#endif

class WTF_CAPABILITY_LOCK Mutex final {
    WTF_MAKE_NONCOPYABLE(Mutex);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(Mutex);
public:
    constexpr Mutex() = default;

    NODELETE SUPPRESS_NODELETE void lock() WTF_ACQUIRES_LOCK()
    {
        pas_lock_lock(&m_lock);
        TSAN_ANNOTATE_HAPPENS_AFTER(this);
    }

    NODELETE SUPPRESS_NODELETE bool tryLock() WTF_ACQUIRES_LOCK_IF(true)
    {
        bool success = pas_lock_try_lock(&m_lock);
        if (success)
            TSAN_ANNOTATE_HAPPENS_AFTER(this);
        return success;
    }

    NODELETE SUPPRESS_NODELETE void unlock() WTF_RELEASES_LOCK()
    {
        TSAN_ANNOTATE_HAPPENS_BEFORE(this);
        pas_lock_unlock(&m_lock);
    }

    NODELETE SUPPRESS_NODELETE void assertIsOwner() const
    {
        pas_lock_assert_held(&m_lock);
    }

private:
    friend class ThreadCondition;

    pas_lock m_lock { };
};

inline void assertIsHeld(const Mutex& lock) WTF_ASSERTS_ACQUIRED_LOCK(lock) { lock.assertIsOwner(); }

class ThreadCondition final {
    WTF_MAKE_NONCOPYABLE(ThreadCondition);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(ThreadCondition);
public:
    constexpr ThreadCondition() = default;

    void wait(Mutex& mutex) WTF_REQUIRES_LOCK(mutex)
    {
        pas_condition_wait(&m_condition, &mutex.m_lock);
    }

    // Returns true if the condition was signaled before absoluteTime, false if the absoluteTime was reached or is in the past.
    bool timedWait(Mutex& mutex, const TimeWithDynamicClockType& absoluteTime) WTF_REQUIRES_LOCK(mutex)
    {
        if (absoluteTime.isInfinity()) {
            if (absoluteTime.secondsSinceEpoch() < 0_s)
                return false;
            wait(mutex);
            return true;
        }

        Seconds timeout = absoluteTime - absoluteTime.nowWithSameClock();
        if (!(timeout > 0_s))
            return false;

        return pas_condition_timed_wait_for(&m_condition, &mutex.m_lock, timeout.nanosecondsAs<uint64_t>());
    }

    void signal()
    {
        pas_condition_signal(&m_condition);
    }

    void broadcast()
    {
        pas_condition_broadcast(&m_condition);
    }

private:
    pas_condition m_condition { };
};

#if USE(PTHREADS)

static constexpr ThreadSpecificKey InvalidThreadSpecificKey = PTHREAD_KEYS_MAX;

inline void threadSpecificKeyCreate(ThreadSpecificKey* key, void (*destructor)(void *))
{
    int error = pthread_key_create(key, destructor);
    if (error)
        CRASH();
}

inline void threadSpecificKeyDelete(ThreadSpecificKey key)
{
    int error = pthread_key_delete(key);
    if (error)
        CRASH();
}

inline void threadSpecificSet(ThreadSpecificKey key, void* value)
{
    pthread_setspecific(key, value);
}

NODELETE SUPPRESS_NODELETE inline void* threadSpecificGet(ThreadSpecificKey key)
{
    return pthread_getspecific(key);
}

#endif

} // namespace WTF

using WTF::Mutex;
using WTF::ThreadCondition;
