/*
 * Copyright (c) 2025 Ian Grunert <ian.grunert@gmail.com>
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#ifndef PAS_THREAD_H
#define PAS_THREAD_H

#include "pas_config.h"
#include "pas_platform.h"
#include <stddef.h>

#if !PAS_OS(WINDOWS)

#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef pthread_t pas_thread_t;
typedef pthread_once_t pas_thread_once_t;
#define PAS_THREAD_ONCE_INIT PTHREAD_ONCE_INIT

typedef void* (*pas_thread_entry_point)(void*);
#define PAS_THREAD_RETURN_TYPE void*
#define PAS_THREAD_RETURN_VALUE NULL

static inline int pas_thread_create(pas_thread_t* thread, pas_thread_entry_point start_routine, void* arg)
{
    return pthread_create(thread, NULL, start_routine, arg);
}

static inline int pas_thread_detach(pas_thread_t thread)
{
    return pthread_detach(thread);
}

static inline pas_thread_t pas_thread_self(void)
{
    return pthread_self();
}

static inline int pas_thread_once(pas_thread_once_t* once_control, void (*init_routine)(void))
{
    return pthread_once(once_control, init_routine);
}

#ifdef __cplusplus
}
#endif

#else /* PAS_OS(WINDOWS) */

/* pas_utils.h includes this header before it defines the PAS_ macros, so the __PAS_ spellings from
   the prefix are the only ones available here. */
#include "pas_utils_prefix.h"

#include <process.h>
#include <stdint.h>
#include <time.h>
#include <windows.h>

__PAS_BEGIN_EXTERN_C;

typedef uintptr_t pas_thread_t;
typedef INIT_ONCE pas_thread_once_t;
#define PAS_THREAD_ONCE_INIT INIT_ONCE_STATIC_INIT

typedef unsigned (*pas_thread_entry_point)(void*);
#define PAS_THREAD_RETURN_TYPE unsigned
#define PAS_THREAD_RETURN_VALUE 0

__PAS_API int pas_thread_create(pas_thread_t* thread, pas_thread_entry_point start_routine, void* arg);
__PAS_API int pas_thread_detach(pas_thread_t thread);
__PAS_API int pas_thread_getname(pas_thread_t thread, char* name, size_t len);
__PAS_API pas_thread_t pas_thread_self(void);
__PAS_API int pas_thread_once(pas_thread_once_t* once_control, void (*init_routine)(void));

__PAS_END_EXTERN_C;

#endif /* PAS_OS(WINDOWS) */

#endif /* PAS_THREAD_H */
