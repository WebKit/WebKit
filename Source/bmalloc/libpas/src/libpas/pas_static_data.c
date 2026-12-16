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

#include "pas_config.h"

#if LIBPAS_ENABLED

#include "pas_static_data.h"

#include "pas_internal_config.h"
#include "pas_utility_heap_config.h"

pas_chapter_static_data pas_chapter_static_data_instance = {
#if PAS_ENABLE_BMALLOC && PAS_ENABLE_MARKED_BLOCK
    .prefault_supply = {
        .target = 0,
        .idle_timeout_in_milliseconds = 10. * 1000.,
        .allocation_should_fail_for_testing = false,
        .fault_in_is_enabled = true,
        .fault_in_is_unsupported = false,
        .supply_lock = PAS_LOCK_INITIALIZER,
        .supply_cond = PAS_CONDITION_INITIALIZER,
        .fault_in_chunk_state = { .allocation_being_faulted_in = 0, .chunk_lock = PAS_LOCK_INITIALIZER },
    },
#endif

    .utility_heap = {
        .support = PAS_UTILITY_HEAP_SUPPORT_INITIALIZER,
        .runtime_config = {
            .lookup_kind = pas_segregated_heap_lookup_primitive,
            .sharing_mode = pas_share_pages,
            .statically_allocated = true,
            .is_part_of_heap = false,
            .directory_size_bound_for_baseline_allocators = PAS_UTILITY_BOUND_FOR_BASELINE_ALLOCATORS,
            .directory_size_bound_for_no_view_cache = PAS_UTILITY_BOUND_FOR_NO_VIEW_CACHE,
            .max_segregated_object_size = PAS_UTILITY_MAX_SEGREGATED_OBJECT_SIZE,
            .max_bitfit_object_size = PAS_UTILITY_MAX_BITFIT_OBJECT_SIZE,
            .view_cache_capacity_for_object_size = pas_heap_runtime_config_zero_view_cache_capacity
        },
        .segregated_heap = {
            .runtime_config = &pas_chapter_static_data_instance.utility_heap.runtime_config,
            .parent_heap = NULL,
            .basic_size_directory_and_head = PAS_COMPACT_ATOMIC_PTR_INITIALIZER,
            .index_to_small_size_directory = pas_chapter_static_data_instance.utility_heap.support.index_to_size_directory,
            .rare_data = PAS_COMPACT_ATOMIC_PTR_INITIALIZER,
            .index_to_small_allocator_index = NULL,
            .small_index_upper_bound = PAS_NUM_UTILITY_SIZE_CLASSES,
        },
    },

    .large_maps = {
        [pas_default_large_map_variant] = {
            .large_map_hashtable = PAS_HASHTABLE_INITIALIZER,
            .small_large_map_hashtable = PAS_HASHTABLE_INITIALIZER,
            .tiny_large_map_hashtable = PAS_HASHTABLE_INITIALIZER,
        },
        [pas_sequestered_large_map_variant] = {
            .large_map_hashtable = PAS_HASHTABLE_INITIALIZER,
            .small_large_map_hashtable = PAS_HASHTABLE_INITIALIZER,
            .tiny_large_map_hashtable = PAS_HASHTABLE_INITIALIZER,
        },
    },

    .immortal_heap = {
        .current = 0,
        .end = 0,
        .overaligned_current = 0,
        .overaligned_end = 0,
        .allocated_external = 0,
        .allocated_internal = 0,
        .allocation_granule = 65536,
    },

    .exclusive_view_template_memo_table = PAS_HASHTABLE_INITIALIZER,

    .heap_table = {
        .table = NULL,
        .bump_index = 0,
    },

    .segregated_exclusive_view_count = 0,
    .segregated_heap_num_size_lookup_rematerializations = 0,
};

_Static_assert(PAS_OFFSETOF(pas_congregation_static_data, core) == 0,
               "PAS_CONGREGATION_CORE_PTR relies on the core being first");

PAS_ALIGNED(64) pas_congregation_static_data pas_congregation_static_data_instance = {
    .core = {
        .compact_heap_reservation = {
            .size = PAS_COMPACT_HEAP_RESERVATION_SIZE,
            .guard_size = 16,
            .base = 0,
            .available_size = 0,
            .bump = 0,
            .top_bump = 0,
#if PAS_PLATFORM(PLAYSTATION)
            .committed = 0,
            .top_committed = 0,
#endif
        },

        .page_malloc = {
            .num_allocated_bytes = 0,
            .cached_alignment = 0,
            .cached_alignment_shift = 0,
#if PAS_OS(DARWIN)
            .decommit_zero_fill = false,
#endif /* PAS_OS(DARWIN) */
        },

        .all_heaps = {
            .first_heap = NULL,
            .count = 0,
        },

        .scavenger = {
            .is_enabled = true,
            .eligibility_notification_has_been_deferred = false,
            .current_state = pas_scavenger_state_no_thread,
            .should_suspend_count = 0,
            .thread_data = NULL,

            .deep_sleep_timeout_in_milliseconds = 10. * 1000.,
#ifdef PAS_LIBMALLOC
            .period_in_milliseconds = 10.,
            .max_epoch_delta = 10ll * 1000ll * 1000ll,
#else
#if PAS_OS(DARWIN) && PAS_X86_64
            .period_in_milliseconds = 125.,
#else
            .period_in_milliseconds = 100.,
#endif
#if PAS_PLATFORM(MAC)
            .max_epoch_delta = 600ll * 1000ll * 1000ll,
#else
            .max_epoch_delta = 300ll * 1000ll * 1000ll,
#endif
#endif

            .did_start_callback = NULL,
            .completion_callback = NULL,
            .will_shut_down_callback = NULL,

            .is_shut_down_enabled = true,
            .tick_count = 0,
#if PAS_OS(DARWIN)
            .requested_qos_class = QOS_CLASS_USER_INITIATED,
#endif
        },

        .heap_lock = PAS_LOCK_INITIALIZER,
        .thread_suspend_lock = PAS_LOCK_INITIALIZER,
    },

    .compact_expendable_memory = {
        .payload = NULL,
    },
    .large_expendable_memory_head = NULL,
    .expendable_memory_version_counter = 1,

    .physical_page_sharing_pool = {
        .base = {
            .first_delta = PAS_VERSIONED_FIELD_INITIALIZER,
            .delta = PAS_SEGMENTED_VECTOR_INITIALIZER,
            .participants = PAS_SEGMENTED_VECTOR_INITIALIZER,
            .current_participant = NULL,
            .participant_by_epoch = PAS_MIN_HEAP_INITIALIZER(pas_page_sharing_pool_min_heap)
        },
        .balance = 0,
        .balancing_enabled = PAS_PAGE_BALANCING_ENABLED,
        .balancing_enabled_for_utility = false,
    },

    .large_sharing_pool = {
        .enabled = true,
        .tree = PAS_RED_BLACK_TREE_INITIALIZER,
        .min_heap = PAS_MIN_HEAP_INITIALIZER(pas_large_sharing_min_heap),
        .aggressive_asserts = false,
        .validate_each_splat = false,
        .epoch_update_mode_setting = pas_large_sharing_pool_forward_min_epoch,
    },

    .page_sharing_participant_epoch_offsets = {
        .segregated = {
            /* Small segregated pages are especially sensitive to decommit */
#if PAS_PLATFORM(MAC)
            [pas_small_segregated_page_config_variant] = 900ull * 1000ull * 1000ull,
#else
            [pas_small_segregated_page_config_variant] = 450ull * 1000ull * 1000ull,
#endif
        },
        .large_sharing_pool = 0,
    },

    .local_allocator_should_stop_count_for_suspend = 5,

    .thread_local_cache_layout = {
        .first_segment = NULL,
        .last_segment = NULL,
        .last_segment_size = 0,
        .next_allocator_index = PAS_LOCAL_ALLOCATOR_UNSELECTED_NUM_INDICES,
        .hashtable = PAS_HASHTABLE_INITIALIZER,
        .hashtable_lock = PAS_LOCK_INITIALIZER,
    },

    .status_reporter = {
        .enabled = 0,
        .period_in_microseconds = 10 * 1000 * 1000,
        .once_control = PTHREAD_ONCE_INIT,
    },

    .thread_local_cache_node_first = NULL,
    .thread_local_cache_node_first_free = NULL,

    .baseline_allocator_table = {
        .table = NULL,
        .num_evictions = 0,
        .bound = PAS_NUM_BASELINE_ALLOCATORS,
        .once_control = PTHREAD_ONCE_INIT,
    },

    .virtual_range_common_lock = PAS_LOCK_INITIALIZER,
};

pas_common_sealable_static_data pas_common_sealable_static_data_instance = {
    .syscall_support = {
        .madv_zero_once_control = PTHREAD_ONCE_INIT,
        .madv_zero_supported = false,
    },
    .epoch = {
        .is_counter = false,
        .current_epoch = 0,
        .is_first_get = true,
    },
    .thread_local_cache_fast_tls = PAS_FAST_TLS_INITIALIZER,
#if PAS_OS(DARWIN)
    .monotonic_time = {
        .timebase_info = { 0, 0 },
        .timebase_info_ptr = NULL,
    },
    .root_for_libmalloc_enumeration = NULL,
    .all_image_infos = NULL,
#endif
};

#endif /* LIBPAS_ENABLED */
