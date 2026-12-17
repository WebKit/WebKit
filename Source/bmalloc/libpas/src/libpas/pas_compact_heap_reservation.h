/*
 * Copyright (c) 2020-2021 Apple Inc. All rights reserved.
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

#ifndef PAS_COMPACT_HEAP_RESERVATION_H
#define PAS_COMPACT_HEAP_RESERVATION_H

#include "pas_aligned_allocation_result.h"
#include "pas_utils.h"

PAS_BEGIN_EXTERN_C;

struct pas_compact_heap_reservation;
typedef struct pas_compact_heap_reservation pas_compact_heap_reservation;

struct pas_compact_heap_reservation {
    size_t size;
    size_t guard_size;
    uintptr_t base;
    size_t available_size;
    size_t bump;
    size_t top_bump;
#if PAS_PLATFORM(PLAYSTATION)
    uintptr_t committed;
    uintptr_t top_committed;
#endif
};

PAS_API extern pas_compact_heap_reservation pas_compact_heap_reservation_instance;

/* The reservation is allocated from two fronts. Allocations that are at least
   PAS_OVERALIGNED_COMPACT_PTR_ALIGN-aligned come from the top, growing down; everything else comes
   from the bottom, growing up (tracked by bump). This keeps the bottom front within reach of
   PAS_DEFINE_COMPACT_PTR, while PAS_DEFINE_OVERALIGNED_COMPACT_PTR can reach either front. Both
   bumps (bump and top_bump in pas_compact_heap_reservation_instance) are offsets from base. */
static inline bool pas_compact_heap_reservation_is_overaligned(size_t alignment)
{
    return alignment >= PAS_OVERALIGNED_COMPACT_PTR_ALIGN;
}

/* FIXME: This should support pas_alignment at some point. */
PAS_API pas_aligned_allocation_result pas_compact_heap_reservation_try_allocate(
    size_t size, size_t alignment);

PAS_END_EXTERN_C;

#endif /* PAS_COMPACT_HEAP_RESERVATION_H */
