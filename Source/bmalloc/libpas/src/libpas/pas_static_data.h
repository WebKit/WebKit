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

#ifndef PAS_STATIC_DATA_H
#define PAS_STATIC_DATA_H

#include "pas_config.h"

#if LIBPAS_ENABLED

#include "pas_baseline_allocator_table.h"
#include "pas_bitfit_page_config_variant.h"
#include "pas_compact_expendable_memory.h"
#include "pas_enumerable_range_list.h"
#include "pas_exclusive_view_template_memo_table.h"
#include "pas_expendable_memory.h"
#include "pas_heap_table.h"
#include "pas_immortal_heap.h"
#include "pas_large_map.h"
#include "pas_large_sharing_pool.h"
#include "pas_lock.h"
#include "pas_page_sharing_pool.h"
#include "pas_prefault_supply.h"
#include "pas_segregated_page_config_variant.h"
#include "pas_static_data_prefix.h"
#include "pas_status_reporter.h"
#include "pas_thread.h"
#include "pas_thread_local_cache_layout.h"
#include "pas_utility_heap.h"
#include "pas_utils.h"

PAS_BEGIN_EXTERN_C;

/* Libpas' static data is structurally divided into three components.
 *   1. A 'chapter' is a collection of pas_heaps and their common metadata.
 *      The metadata associated with a chapter (`pas_chapter_static_data`)
 *      can be instantiated multiple times within a single process.
 *      Chapter metadata is generally mutable.
 *   2. The 'congregation' is the metadata necessarily shared between all chapters.
 *      This metadata (`pas_congregation_static_data`) principally concerns
 *      management of the virtual address space, physical memory (incl.
 *      decommit/recommit), and the scavenger.
 *      Commons metadata is mutable but may be subject to additional
 *      protections, e.g. it may be mprotected to PROT_READ while not in use.
 *   3. 'common' metadata, which is divided into const, sealable, and test-only
 *      components. There is intentionally no globally mutable metadata
 *      available in development builds.
 *      - `pas_common_sealable_static_data`
 *      - `pas_common_testonly_static_data`
 */

/* The structs' fields are what used to be separate globals and statics. Each struct has one
   definition, in pas_static_data.c. The parts that libpas's core headers read from inline code (the
   congregation's core and the common sealable data) are in pas_static_data_prefix.h instead.

   The member types stay defined in their own modules' headers, which this header includes, so a
   header that this one includes (directly or not) must not refer to a chapter from inline code;
   such inline code goes in a separate header (e.g. pas_prefault_supply_inlines.h) that includes
   this one. Macros are fine, since they are only expanded where they are used. */

struct pas_thread_local_cache_node;
typedef struct pas_thread_local_cache_node pas_thread_local_cache_node;

struct pas_chapter_static_data;
typedef struct pas_chapter_static_data pas_chapter_static_data;

struct pas_chapter_static_data {
#if PAS_ENABLE_BMALLOC && PAS_ENABLE_MARKED_BLOCK
    pas_prefault_supply prefault_supply;
#endif
    pas_utility_heap utility_heap;
    pas_large_map large_maps[PAS_NUM_LARGE_MAP_VARIANTS];
    pas_immortal_heap immortal_heap;
    pas_exclusive_view_template_memo_table exclusive_view_template_memo_table;
    pas_heap_table heap_table;
    size_t segregated_exclusive_view_count;
    unsigned segregated_heap_num_size_lookup_rematerializations;
    pas_enumerable_range_list payload_reservation_page_list;
};

PAS_API extern pas_chapter_static_data pas_chapter_static_data_instance;

struct pas_large_expendable_memory;
typedef struct pas_large_expendable_memory pas_large_expendable_memory;

struct pas_congregation_static_data {
    /* Must be first; see PAS_CONGREGATION_CORE_PTR. */
    pas_congregation_core core;

    pas_compact_expendable_memory compact_expendable_memory;
    pas_large_expendable_memory* large_expendable_memory_head;
    pas_expendable_memory_state_version expendable_memory_version_counter;

    pas_physical_page_sharing_pool physical_page_sharing_pool;
    pas_large_sharing_pool large_sharing_pool;

    pas_page_sharing_participant_epoch_offsets page_sharing_participant_epoch_offsets;

    pas_enumerable_range_list large_heap_physical_page_sharing_cache_page_list;
    uint8_t local_allocator_should_stop_count_for_suspend;
    pas_thread_local_cache_layout_data thread_local_cache_layout;
    pas_status_reporter status_reporter;
    pas_thread_local_cache_node* thread_local_cache_node_first;
    pas_thread_local_cache_node* thread_local_cache_node_first_free;
    /* If this is set to non-NULL, then all pthread_log calls from other threads wait. */
    pthread_t thread_that_is_crash_logging;
    pas_baseline_allocator_table baseline_allocator_table;
    pas_enumerable_range_list enumerable_page_malloc_page_list;
    PAS_ALIGNED(64) pas_lock virtual_range_common_lock;
};

PAS_END_EXTERN_C;

#endif /* LIBPAS_ENABLED */

#endif /* PAS_STATIC_DATA_H */
