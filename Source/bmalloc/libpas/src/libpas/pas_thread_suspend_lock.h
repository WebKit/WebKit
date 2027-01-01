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

#ifndef PAS_THREAD_SUSPEND_LOCK_H
#define PAS_THREAD_SUSPEND_LOCK_H

#include "pas_lock.h"
#if PAS_OS(LINUX)
#include <pthread.h>
#include <signal.h>
#endif

PAS_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

PAS_BEGIN_EXTERN_C;

PAS_DECLARE_LOCK(pas_thread_suspend);

bool pas_thread_suspend_is_supported(void);

#if PAS_OS(LINUX)
/* libpas can install a signal handler for suspensions, or it can be
 * driven by the client's signal handler, which calls pas_thread_suspend_try_handle_signal()
 * first and carries on with its own suspension when that returns false. */
PAS_API void pas_thread_suspend_set_signal(int signal);
PAS_API void pas_thread_suspend_install_signal(int signal);
PAS_API bool pas_thread_suspend_try_handle_signal(void);
PAS_API void pas_thread_suspend_suspend(pthread_t thread);
PAS_API void pas_thread_suspend_resume(pthread_t thread);
#endif

PAS_END_EXTERN_C;

PAS_ALLOW_UNSAFE_BUFFER_USAGE_END

#endif /* PAS_THREAD_SUSPEND_LOCK_H */
