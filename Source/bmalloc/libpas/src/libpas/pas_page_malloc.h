/*
 * Copyright (c) 2018-2022 Apple Inc. All rights reserved.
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

#ifndef PAS_PAGE_MALLOC_H
#define PAS_PAGE_MALLOC_H

#include "pas_aligned_allocation_result.h"
#include "pas_alignment.h"
#include "pas_memory_flavor.h"
#include "pas_thread.h"
#include "pas_utils.h"

#if PAS_OS(LINUX)
#include <sys/mman.h>
#endif

/* A Linux kernel before 5.14 rejects MADV_POPULATE_WRITE at run time even when the headers define
   it, so pas_page_malloc_fault_in_without_writing can still fail where this is 1. */
#if PAS_OS(DARWIN) || (PAS_OS(LINUX) && defined(MADV_POPULATE_WRITE))
#define PAS_PAGE_MALLOC_CAN_FAULT_IN_WITHOUT_WRITING 1
#else
#define PAS_PAGE_MALLOC_CAN_FAULT_IN_WITHOUT_WRITING 0
#endif

PAS_BEGIN_EXTERN_C;

struct pas_page_malloc_data;
typedef struct pas_page_malloc_data pas_page_malloc_data;

struct pas_page_malloc_data {
    size_t num_allocated_bytes;
    size_t cached_alignment;
    size_t cached_alignment_shift;
#if PAS_OS(DARWIN)
    bool decommit_zero_fill;
#endif /* PAS_OS(DARWIN) */
};

PAS_API extern pas_page_malloc_data pas_page_malloc_data_instance;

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

PAS_API extern pas_syscall_support_data pas_syscall_support_data_instance;

/* Writes one byte per page so that the physical memory is in place before anyone reads or writes
   the range for real. */
PAS_API void pas_page_malloc_populate(void* base, size_t size);

/* Faults the pages of the range in without writing to them, so it is safe on memory that someone
   else is already using. The range must stay mapped and committed until this returns: it is read,
   and on Darwin pages that a decommit left resident are taken back, which on a decommitted range
   would make them count against the process again behind the heap's back. Returns false where the
   OS has no way to do this, having done nothing. */
PAS_API bool pas_page_malloc_fault_in_without_writing(void* base, size_t size, pas_memory_flavor flavor);

PAS_API PAS_NEVER_INLINE size_t pas_page_malloc_alignment_slow(void);

static inline size_t pas_page_malloc_alignment(void)
{
    if (!pas_page_malloc_data_instance.cached_alignment)
        pas_page_malloc_data_instance.cached_alignment = pas_page_malloc_alignment_slow();
    return pas_page_malloc_data_instance.cached_alignment;
}

PAS_API PAS_NEVER_INLINE size_t pas_page_malloc_alignment_shift_slow(void);

static inline size_t pas_page_malloc_alignment_shift(void)
{
    if (!pas_page_malloc_data_instance.cached_alignment_shift)
        pas_page_malloc_data_instance.cached_alignment_shift = pas_page_malloc_alignment_shift_slow();
    return pas_page_malloc_data_instance.cached_alignment_shift;
}

PAS_API pas_aligned_allocation_result
pas_page_malloc_try_allocate_without_deallocating_padding(
    size_t size, pas_alignment alignment, pas_memory_flavor flavor);

PAS_API void pas_page_malloc_deallocate(void* base, size_t size);

/* Zeroes the pages in place without changing how they are mapped: with madvise where possible, and otherwise by
   remapping them exactly as memory of this flavor is mapped to begin with. */
PAS_API void pas_page_malloc_zero_fill(void* base, size_t size, pas_memory_flavor flavor);

/* For tests: picks how pas_page_malloc_zero_fill zeroes memory where MADV_ZERO exists. true tries MADV_ZERO first
   (falling back to remapping if it fails); false always remaps. Does nothing where MADV_ZERO isn't available. */
PAS_API void pas_page_malloc_set_madv_zero_supported_for_testing(bool supported);

/* This even works if size < pas_page_malloc_alignment so long as the range [base, base+size) is
   entirely within a page according to pas_page_malloc_alignment. */
PAS_API void pas_page_malloc_commit(void* base, size_t size, pas_memory_flavor flavor);
PAS_API void pas_page_malloc_decommit(void* base, size_t size, pas_memory_flavor flavor);

/* In testing mode, we have commit/decommit mprotect the memory as a way of helping us see if we are
   accidentally reading or writing that memory. But sometimes we use commit/decommit in a way that prevents
   us from making such assertions, like if we allow some reads and writes to decommitted memory in rare
   cases.

   The is_symmetric flag controls whether the OS primitive is strictly symmetric (commit/decommit must be
   paired; reads after decommit fault) or asymmetric (reads after decommit zero-fill via the page-fault
   handler). Only usable when PAS_USE_SYMMETRIC_PAGE_ALLOCATION is true */
PAS_API void pas_page_malloc_commit_without_mprotect(
    void* base, size_t size, bool is_symmetric, pas_memory_flavor flavor);
PAS_API void pas_page_malloc_decommit_without_mprotect(
    void* base, size_t size, bool is_symmetric, pas_memory_flavor flavor);

PAS_END_EXTERN_C;

#endif /* PAS_PAGE_MALLOC_H */

