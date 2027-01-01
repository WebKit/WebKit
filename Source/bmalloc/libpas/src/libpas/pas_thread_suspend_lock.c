/*
 * Copyright (c) 2022 Apple Inc. All rights reserved.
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

#if LIBPAS_ENABLED

#include "pas_thread_suspend_lock.h"

#include "pas_zero_memory.h"

#if PAS_OS(LINUX)
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#endif

PAS_DEFINE_LOCK(pas_thread_suspend);

#if PAS_OS(LINUX)

/* This follows WTF::Thread::suspend() and resume(), but we do not collect 
 * register state. The client registers the signal once, with
 * set_signal() if it has its own handler, which must call 
 * handle_signal(), or with install_signal() to let us install 
 * one. */

enum suspend_state {
    suspend_state_none,
    suspend_state_suspend_requested,
    suspend_state_suspended,
    suspend_state_resume_requested
};

static int suspend_signal;
static sem_t suspend_semaphore;
static volatile pthread_t suspend_target;
static volatile sig_atomic_t suspend_state;

void pas_thread_suspend_set_signal(int signal)
{
    int result;

    pas_thread_suspend_lock_lock();

    PAS_ASSERT(signal);
    PAS_ASSERT(suspend_state == suspend_state_none);
    if (suspend_signal)
        pas_panic("libpas suspend_signal already set to %d, cannot switch to signal %d.\n", suspend_signal, signal);

    result = sem_init(&suspend_semaphore, 0, 0);
    PAS_ASSERT(!result, errno);
    suspend_signal = signal;

    pas_thread_suspend_lock_unlock();
}

static void default_signal_handler(int signal)
{
    if (!pas_thread_suspend_try_handle_signal())
        pas_panic("libpas got unexpected signal in default_signal_handler\n", signal);
}

void pas_thread_suspend_install_signal(int signal)
{
    struct sigaction old_action;
    struct sigaction action;
    int result;

    result = sigaction(signal, NULL, &old_action);
    PAS_ASSERT(!result, errno);
    if (old_action.sa_handler != SIG_DFL)
        pas_panic("libpas cannot take signal %d to suspend threads: something else in the process handles it.\n", signal);

    pas_zero_memory(&action, sizeof(action));
    sigemptyset(&action.sa_mask);
    sigaddset(&action.sa_mask, signal);
    action.sa_handler = default_signal_handler;
    action.sa_flags = SA_RESTART;
    result = sigaction(signal, &action, NULL);
    PAS_ASSERT(!result, errno);

    pas_thread_suspend_set_signal(signal);
}

bool pas_thread_suspend_try_handle_signal(void)
{
    sigset_t mask;
    int saved_errno;
    bool is_target;

    if (suspend_state == suspend_state_none)
        return false;
    pas_thread_suspend_lock_assert_held();

    is_target = pthread_self() == suspend_target;

    if (is_target && suspend_state == suspend_state_resume_requested)
        return true;

    if (!is_target || suspend_state != suspend_state_suspend_requested)
        pas_panic("libpas got unexpected signal in pas_thread_suspend_try_handle_signal\n");

    suspend_state = suspend_state_suspended;

    saved_errno = errno;
    sem_post(&suspend_semaphore);
    sigfillset(&mask);
    sigdelset(&mask, suspend_signal);
    do {
        sigsuspend(&mask);
    } while (suspend_state != suspend_state_resume_requested);
    sem_post(&suspend_semaphore);
    errno = saved_errno;
    return true;
}

static void signal_and_wait(pthread_t thread)
{
    int result = pthread_kill(thread, suspend_signal);
    PAS_ASSERT(!result, result);
    while (sem_wait(&suspend_semaphore))
        PAS_ASSERT(errno == EINTR, errno);
}

void pas_thread_suspend_suspend(pthread_t thread)
{
    pas_thread_suspend_lock_assert_held();
    PAS_ASSERT(suspend_signal);
    PAS_ASSERT(thread != pthread_self());
    PAS_ASSERT(suspend_state == suspend_state_none);
    suspend_target = thread;
    suspend_state = suspend_state_suspend_requested;
    signal_and_wait(thread);
    PAS_ASSERT(suspend_state == suspend_state_suspended);
}

void pas_thread_suspend_resume(pthread_t thread)
{
    pas_thread_suspend_lock_assert_held();
    PAS_ASSERT(thread == suspend_target);
    PAS_ASSERT(suspend_state == suspend_state_suspended);
    suspend_state = suspend_state_resume_requested;
    signal_and_wait(thread);
    suspend_state = suspend_state_none;
}

#endif /* PAS_OS(LINUX) */

bool pas_thread_suspend_is_supported(void)
{
#if PAS_OS(LINUX)
    return !!suspend_signal;
#else
    return true;
#endif
}

#endif /* LIBPAS_ENABLED */
