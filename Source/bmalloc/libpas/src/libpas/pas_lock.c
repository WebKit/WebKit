/*
 * Copyright (c) 2020-2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "pas_config.h"

#include "pas_lock.h"

#if !PAS_OS(DARWIN)

#include "pas_futex.h"

#if PAS_OS(LINUX)
#include <sys/syscall.h>
#include <unistd.h>
#elif PAS_OS(FREEBSD) && !PAS_PLATFORM(PLAYSTATION)
#include <pthread_np.h>
#endif

#if !PAS_OS(WINDOWS)

#if PAS_OS(LINUX)

static unsigned pas_lock_compute_thread_id(void)
{
    return (unsigned)syscall(SYS_gettid);
}

#elif PAS_OS(FREEBSD) && !PAS_PLATFORM(PLAYSTATION)

static unsigned pas_lock_compute_thread_id(void)
{
    return (unsigned)pthread_getthreadid_np();
}

#else

/* No portable thread id here is known to stay below 2^31, so each thread draws one from a
   process-wide counter instead. */
static unsigned pas_lock_next_thread_id = 1;

static unsigned pas_lock_compute_thread_id(void)
{
    return __atomic_fetch_add(&pas_lock_next_thread_id, 1, __ATOMIC_RELAXED);
}

#endif

#if PAS_PLATFORM(PLAYSTATION)

static __thread unsigned pas_lock_cached_thread_id;

unsigned pas_lock_current_thread_id(void)
{
    unsigned thread_id = pas_lock_cached_thread_id;
    if (PAS_LIKELY(thread_id))
        return thread_id;
    thread_id = pas_lock_compute_thread_id();
    PAS_ASSERT(thread_id && !(thread_id & PAS_LOCK_HAS_WAITERS_BIT));
    pas_lock_cached_thread_id = thread_id;
    return thread_id;
}

#else

__thread unsigned pas_lock_cached_thread_id;

unsigned pas_lock_current_thread_id_slow(void)
{
    unsigned thread_id = pas_lock_compute_thread_id();
    PAS_ASSERT(thread_id && !(thread_id & PAS_LOCK_HAS_WAITERS_BIT));
    pas_lock_cached_thread_id = thread_id;
    return thread_id;
}

#endif

#endif /* !PAS_OS(WINDOWS) */

void pas_lock_lock_slow(pas_lock* lock, unsigned thread_id, unsigned expected)
{
    for (;;) {
        unsigned sleeping_value;

        if (!expected) {
            /* Acquire with the waiters bit set: other threads may still be asleep, and the next unlock
               must wake them. */
            if (__atomic_compare_exchange_n(&lock->futex, &expected, thread_id | PAS_LOCK_HAS_WAITERS_BIT, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                return;
            continue;
        }

        PAS_ASSERT((expected & ~PAS_LOCK_HAS_WAITERS_BIT) != thread_id);

        sleeping_value = expected | PAS_LOCK_HAS_WAITERS_BIT;
        if (expected != sleeping_value
            && !__atomic_compare_exchange_n(&lock->futex, &expected, sleeping_value, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            continue;

        pas_futex_wait(&lock->futex, sleeping_value);
        expected = __atomic_load_n(&lock->futex, __ATOMIC_RELAXED);
    }
}

void pas_lock_unlock_slow(pas_lock* lock)
{
    pas_futex_wake_one(&lock->futex);
}

#endif /* !PAS_OS(DARWIN) */
