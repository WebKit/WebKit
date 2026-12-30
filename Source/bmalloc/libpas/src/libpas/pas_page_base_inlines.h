/*
 * Copyright (c) 2020 Apple Inc. All rights reserved.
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

#ifndef PAS_PAGE_BASE_INLINES_H
#define PAS_PAGE_BASE_INLINES_H

#include "pas_log.h"
#include "pas_page_base.h"

PAS_BEGIN_EXTERN_C;

typedef struct {
    bool did_find_empty_granule;

    /* The rest is only read by the assertions in pas_page_base_free_granule_uses_in_range_action,
       once one has failed. */
    pas_page_granule_use_count* use_counts;
    uintptr_t begin_offset;
    uintptr_t end_offset;
    size_t page_size;
    size_t granule_size;
    uint8_t min_align_shift;
    pas_page_config_kind page_config_kind;
    pas_page_config_size_category page_config_size_category;
} pas_page_base_free_granule_uses_in_range_data;

/* The next three functions describe the page for those assertions. */

/* Enough of the page config to tell which heap's pages these are without a symbolicated binary.
   Bits 0-7: page_config_kind. Bits 8-15: page_config_size_category. Bits 16-23: min_align_shift.
   Bits 24-31: log2 of the page size. Bits 32-39: log2 of the granule size. */
static inline uint64_t pas_page_base_free_granule_uses_config_signature(
    pas_page_base_free_granule_uses_in_range_data* data)
{
    return (uint64_t)data->page_config_kind
        | ((uint64_t)data->page_config_size_category << 8)
        | ((uint64_t)data->min_align_shift << 16)
        | ((uint64_t)pas_log2(data->page_size) << 24)
        | ((uint64_t)pas_log2(data->granule_size) << 32);
}

PAS_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN
static inline uintptr_t pas_page_base_free_granule_uses_granule_index(
    pas_page_base_free_granule_uses_in_range_data* data,
    pas_page_granule_use_count* use_count_ptr)
{
    return (uintptr_t)(use_count_ptr - data->use_counts);
}

/* The use counts of the eight granules in the aligned group around the failing one, one per byte,
   lowest granule in the lowest byte. Shows whether only this granule is off or its neighbors are
   too. */
static inline uint64_t pas_page_base_free_granule_uses_neighborhood(
    pas_page_base_free_granule_uses_in_range_data* data,
    pas_page_granule_use_count* use_count_ptr)
{
    uintptr_t num_granules;
    uintptr_t begin;
    uintptr_t index;
    uint64_t result;

    num_granules = data->page_size / data->granule_size;
    begin = pas_page_base_free_granule_uses_granule_index(data, use_count_ptr) & ~(uintptr_t)7;
    result = 0;
    for (index = begin; index < begin + 8 && index < num_granules; ++index)
        result |= (uint64_t)data->use_counts[index] << (8 * (index - begin));
    return result;
}
PAS_ALLOW_UNSAFE_BUFFER_USAGE_END

static PAS_ALWAYS_INLINE void pas_page_base_free_granule_uses_in_range_action(
    pas_page_granule_use_count* use_count_ptr,
    void* arg)
{
    static const bool verbose = false;

    pas_page_base_free_granule_uses_in_range_data* data;
    pas_page_granule_use_count use_count;

    data = (pas_page_base_free_granule_uses_in_range_data*)arg;

    if (verbose)
        pas_log("Decrementing use count at %p\n", use_count_ptr);

    use_count = *use_count_ptr;

    /* I'm assuming that we do have available cycles for asserts here. The values are only computed
       once an assertion fails. */
    PAS_ASSERT(use_count,
               pas_page_base_free_granule_uses_config_signature(data),
               pas_page_base_free_granule_uses_granule_index(data, use_count_ptr),
               data->begin_offset,
               data->end_offset,
               (uintptr_t)data->use_counts,
               pas_page_base_free_granule_uses_neighborhood(data, use_count_ptr));
    PAS_ASSERT(use_count != PAS_PAGE_GRANULE_DECOMMITTED,
               pas_page_base_free_granule_uses_config_signature(data),
               pas_page_base_free_granule_uses_granule_index(data, use_count_ptr),
               data->begin_offset,
               data->end_offset,
               (uintptr_t)data->use_counts,
               pas_page_base_free_granule_uses_neighborhood(data, use_count_ptr));

    use_count--;

    *use_count_ptr = use_count;

    if (!use_count)
        data->did_find_empty_granule = true;
}

/* Returns true if we found an empty granule. */
static PAS_ALWAYS_INLINE bool pas_page_base_free_granule_uses_in_range(
    pas_page_granule_use_count* use_count_ptr,
    uintptr_t begin_offset,
    uintptr_t end_offset,
    pas_page_base_config page_config)
{
    pas_page_base_free_granule_uses_in_range_data free_uses_in_range_data;
    free_uses_in_range_data.did_find_empty_granule = false;
    free_uses_in_range_data.use_counts = use_count_ptr;
    free_uses_in_range_data.begin_offset = begin_offset;
    free_uses_in_range_data.end_offset = end_offset;
    free_uses_in_range_data.page_size = page_config.page_size;
    free_uses_in_range_data.granule_size = page_config.granule_size;
    free_uses_in_range_data.min_align_shift = page_config.min_align_shift;
    free_uses_in_range_data.page_config_kind = page_config.page_config_kind;
    free_uses_in_range_data.page_config_size_category = page_config.page_config_size_category;

    pas_page_granule_for_each_use_in_range(
        use_count_ptr,
        begin_offset,
        end_offset,
        page_config.page_size,
        page_config.granule_size,
        pas_page_base_free_granule_uses_in_range_action,
        &free_uses_in_range_data);
    
    return free_uses_in_range_data.did_find_empty_granule;
}

PAS_END_EXTERN_C;

#endif /* PAS_PAGE_BASE_INLINES_H */

