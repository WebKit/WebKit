/*
 * Copyright (c) 2019 Apple Inc. All rights reserved.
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

#ifndef PAS_MONOTONIC_TIME_H
#define PAS_MONOTONIC_TIME_H

#include "pas_utils.h"

#if PAS_OS(DARWIN)
#include <mach/mach_time.h>
#endif

PAS_BEGIN_EXTERN_C;

#if PAS_OS(DARWIN)
struct pas_monotonic_time_data;
typedef struct pas_monotonic_time_data pas_monotonic_time_data;

struct pas_monotonic_time_data {
    mach_timebase_info_data_t timebase_info;

    /* NULL until timebase_info is filled in, and then &timebase_info. The fast path loads only this,
       and reads timebase_info through it, so it needs no barrier of its own: the slow path fences
       between filling in timebase_info and publishing it here. */
    mach_timebase_info_data_t* timebase_info_ptr;
};

PAS_API extern pas_monotonic_time_data pas_monotonic_time_data_instance;
#endif /* PAS_OS(DARWIN) */

PAS_API uint64_t pas_get_current_monotonic_time_nanoseconds(void);

PAS_END_EXTERN_C;

#endif /* PAS_MONOTONIC_TIME_H */

