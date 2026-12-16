/*
 * Copyright (c) 2026 Apple Inc. All rights reserved.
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

#ifndef PAS_PAGE_MALLOC_PREFIX_H
#define PAS_PAGE_MALLOC_PREFIX_H

/* The types of pas_page_malloc's static data, apart from pas_page_malloc.h, whose inline functions
   read that data: pas_static_data_prefix.h needs these types without those functions. Unlike the
   other _prefix.h headers, this one uses the ordinary pas_ names and may include other light
   headers. */

#include "pas_config.h"
#include "pas_thread.h"
#include "pas_utils.h"

PAS_BEGIN_EXTERN_C;

struct pas_page_malloc_data;
typedef struct pas_page_malloc_data pas_page_malloc_data;

struct pas_page_malloc_data {
    PAS_ALIGNED(64) size_t num_allocated_bytes;
    PAS_ALIGNED(64) size_t cached_alignment;
    size_t cached_alignment_shift;
#if PAS_OS(DARWIN)
    bool decommit_zero_fill;
#endif /* PAS_OS(DARWIN) */
};


/* What the running kernel turned out to support, for system calls that may be defined at build time
   but rejected at run time. Each is probed once, on first use. */
struct pas_syscall_support_data;
typedef struct pas_syscall_support_data pas_syscall_support_data;

struct pas_syscall_support_data {
    /* It is possible that MADV_ZERO is defined but still not supported by the running OS. In this
       case, we check once to see if we get ENOTSUP, and if so we thereafter short-circuit to the
       fallback (mmap), thus avoiding the extra overhead of calling into madvise(MADV_ZERO) every
       time. Only used where pas_page_malloc.c can use MADV_ZERO at all. */
    pthread_once_t madv_zero_once_control;
    bool madv_zero_supported;
};

PAS_END_EXTERN_C;

#endif /* PAS_PAGE_MALLOC_PREFIX_H */
