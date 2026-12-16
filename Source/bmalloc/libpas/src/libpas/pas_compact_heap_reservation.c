/*
 * Copyright (c) 2018-2021 Apple Inc. All rights reserved.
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

#include "pas_compact_heap_reservation.h"

#include "pas_heap_lock.h"
#include "pas_page_malloc.h"
#include "pas_static_data_prefix.h"

#if PAS_PLATFORM(PLAYSTATION)
#include <memory-extra.h>
#endif

_Static_assert(PAS_COMPACT_HEAP_RESERVATION_SIZE
               <= ((size_t)1 << PAS_COMPACT_PTR_BITS << PAS_OVERALIGNED_COMPACT_PTR_ALIGN_SHIFT),
               "PAS_DEFINE_OVERALIGNED_COMPACT_PTR must be able to reach the whole compact heap reservation");

static void initialize_if_necessary(void)
{
    pas_aligned_allocation_result page_result;

    if (PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base)
        return;

#if PAS_PLATFORM(PLAYSTATION)
    pas_zero_memory(&page_result, sizeof(pas_aligned_allocation_result));

    page_result.result = memory_extra_vss_reserve(PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.size, pas_page_malloc_alignment());
    PAS_ASSERT(page_result.result);
#else
    page_result = pas_page_malloc_try_allocate_without_deallocating_padding(
        PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.size, pas_alignment_create_trivial(), pas_memory_flavor_plain);
    PAS_ASSERT(!page_result.left_padding_size);
    PAS_ASSERT(!page_result.right_padding_size);
    PAS_ASSERT(page_result.result);
    PAS_ASSERT(page_result.result_size == PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.size);
#endif

    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base =
        (uintptr_t)page_result.result - PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.guard_size;
    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.available_size =
        PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.size - PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.guard_size;
    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.bump = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.guard_size;
    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_bump = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.available_size;

    // Compact pointers encode offsets from the base, so the base must be at least as aligned
    // as anything they point at.
    PAS_ASSERT(pas_is_aligned(PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base, PAS_OVERALIGNED_COMPACT_PTR_ALIGN));

#if PAS_PLATFORM(PLAYSTATION)
    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.committed =
        PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base + PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.guard_size;
    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_committed = pas_round_up_to_power_of_2(
        PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base + PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.available_size,
        pas_page_malloc_alignment());
#endif
}

static pas_aligned_allocation_result try_allocate_bottom(size_t size, size_t alignment)
{
    pas_aligned_allocation_result result;
    uintptr_t bottom_end;
    uintptr_t padding_start;
    uintptr_t allocation_start;
    uintptr_t allocation_end;

    // The bottom front holds everything that PAS_DEFINE_COMPACT_PTR might point at, so it must
    // stay within that pointer's reach, in addition to not running into the top front.
    bottom_end = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base + PAS_MIN(
        PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_bump,
        (PAS_COMPACT_PTR_MASK + 1) << PAS_INTERNAL_MIN_ALIGN_SHIFT);
    padding_start = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base + PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.bump;
    allocation_start = pas_round_up_to_power_of_2(padding_start, alignment);

    if (allocation_start > bottom_end
        || allocation_start < padding_start
        || bottom_end - allocation_start < size)
        return pas_aligned_allocation_result_create_empty();

    allocation_end = allocation_start + size;

    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.bump = allocation_end - PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base;

#if PAS_PLATFORM(PLAYSTATION)
    if (PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.committed < allocation_end && size > 0) {
        uintptr_t need_commit_start;
        uintptr_t need_commit_end;
        uintptr_t page_size;

        page_size = pas_page_malloc_alignment();

        need_commit_start = pas_round_down_to_power_of_2(allocation_start, page_size);
        need_commit_end = pas_round_up_to_power_of_2(allocation_end, page_size);

        if (need_commit_start < PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.committed)
            need_commit_start = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.committed;

        // The top front may have already committed the page that the two fronts share.
        if (need_commit_end > PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_committed)
            need_commit_end = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_committed;

        if (need_commit_start < need_commit_end) {
            bool success;
            success = memory_extra_vss_commit((void*)need_commit_start, need_commit_end - need_commit_start, true, -1);
            PAS_ASSERT(success);
        }

        PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.committed = pas_round_up_to_power_of_2(allocation_end, page_size);
    }
#endif

    result.left_padding = (void*)padding_start;
    result.left_padding_size = allocation_start - padding_start;
    result.result = (void*)allocation_start;
    result.result_size = allocation_end - allocation_start;
    result.right_padding = (void*)allocation_end;
    result.right_padding_size = 0;
    result.zero_mode = pas_zero_mode_is_all_zero;

    return result;
}

static pas_aligned_allocation_result try_allocate_top(size_t size, size_t alignment)
{
    pas_aligned_allocation_result result;
    uintptr_t top_start;
    uintptr_t padding_end;
    uintptr_t allocation_start;
    uintptr_t allocation_end;

    top_start = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base + PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.bump;
    padding_end = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base + PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_bump;

    PAS_ASSERT(padding_end >= top_start);

    if (padding_end - top_start < size)
        return pas_aligned_allocation_result_create_empty();

    allocation_start = pas_round_down_to_power_of_2(padding_end - size, alignment);

    if (allocation_start < top_start)
        return pas_aligned_allocation_result_create_empty();

    allocation_end = allocation_start + size;

    PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_bump = allocation_start - PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.base;

#if PAS_PLATFORM(PLAYSTATION)
    if (PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_committed > allocation_start && size > 0) {
        uintptr_t need_commit_start;
        uintptr_t need_commit_end;
        uintptr_t page_size;

        page_size = pas_page_malloc_alignment();

        need_commit_start = pas_round_down_to_power_of_2(allocation_start, page_size);
        need_commit_end = pas_round_up_to_power_of_2(allocation_end, page_size);

        if (need_commit_end > PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_committed)
            need_commit_end = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_committed;

        // The bottom front may have already committed the page that the two fronts share.
        if (need_commit_start < PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.committed)
            need_commit_start = PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.committed;

        if (need_commit_start < need_commit_end) {
            bool success;
            success = memory_extra_vss_commit((void*)need_commit_start, need_commit_end - need_commit_start, true, -1);
            PAS_ASSERT(success);
        }

        PAS_CONGREGATION_CORE_PTR->compact_heap_reservation.top_committed = pas_round_down_to_power_of_2(allocation_start, page_size);
    }
#endif

    result.left_padding = (void*)allocation_start;
    result.left_padding_size = 0;
    result.result = (void*)allocation_start;
    result.result_size = allocation_end - allocation_start;
    result.right_padding = (void*)allocation_end;
    result.right_padding_size = padding_end - allocation_end;
    result.zero_mode = pas_zero_mode_is_all_zero;

    return result;
}

pas_aligned_allocation_result pas_compact_heap_reservation_try_allocate(size_t size, size_t alignment)
{
    // PAS_INTERNAL_MIN_ALIGN is the smallest alignment used to compact pointers, so we
    // have to align to at least that alignment.
    PAS_ASSERT(alignment >= PAS_INTERNAL_MIN_ALIGN);
    
    pas_heap_lock_assert_held();

    initialize_if_necessary();

    if (pas_compact_heap_reservation_is_overaligned(alignment))
        return try_allocate_top(size, alignment);
    return try_allocate_bottom(size, alignment);
}

#endif /* LIBPAS_ENABLED */
