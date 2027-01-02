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

#ifndef PAS_STATIC_DATA_PREFIX_H
#define PAS_STATIC_DATA_PREFIX_H

#include "pas_config.h"

#if LIBPAS_ENABLED

#include "pas_all_heaps.h"
#include "pas_compact_heap_reservation.h"
#include "pas_epoch.h"
#include "pas_fast_tls.h"
#include "pas_lock.h"
#include "pas_monotonic_time.h"
#include "pas_page_malloc_prefix.h"
#include "pas_scavenger.h"
#include "pas_utils.h"

PAS_BEGIN_EXTERN_C;

/* The static data that libpas's core headers read from inline code: the congregation's core and
   the common sealable data (see pas_static_data.h for what those are).

   Everything this header includes must be light: none of it may read this data from inline code,
   since the headers that do (pas_heap_lock.h, pas_compact_ptr.h, pas_page_malloc.h,
   pas_thread_local_cache.h, ...) include this one. */

struct pas_congregation_core;
typedef struct pas_congregation_core pas_congregation_core;

struct pas_congregation_core {
    /* Read-mostly: the compact heap reservation's base is read by every compact pointer decode,
       and the page malloc data's cached alignment by every page-size query. */
    pas_compact_heap_reservation compact_heap_reservation;
    pas_page_malloc_data page_malloc;
    pas_all_heaps all_heaps;
    pas_scavenger scavenger;

    /* Written by every lock and unlock, so each is on a cache line of its own, away from the
       read-mostly data above. */
    PAS_ALIGNED(64) pas_lock heap_lock;
    PAS_ALIGNED(64) pas_lock thread_suspend_lock;
};

struct pas_chapter_static_data;
typedef struct pas_chapter_static_data pas_chapter_static_data;

PAS_API extern pas_chapter_static_data pas_chapter_static_data_instance;

struct pas_congregation_static_data;
typedef struct pas_congregation_static_data pas_congregation_static_data;

/* Declared with its alignment, since the type is incomplete here and code that only includes this
   header would otherwise have to assume the worst. */
PAS_API extern PAS_ALIGNED(64) pas_congregation_static_data pas_congregation_static_data_instance;

/* The core is the first member of pas_congregation_static_data (pas_static_data.c checks this), so
   it can be reached from here without the congregation's complete type, which needs heavy
   headers. */
#define PAS_CONGREGATION_CORE_PTR ((pas_congregation_core*)&pas_congregation_static_data_instance)

#if PAS_OS(DARWIN)
struct pas_dyld_all_image_infos_64;
struct pas_root;
typedef struct pas_root pas_root;
#endif

struct pas_common_sealable_static_data;
typedef struct pas_common_sealable_static_data pas_common_sealable_static_data;

/* Data that is set once, typically on first use, and could then be made read-only. */
struct pas_common_sealable_static_data {
    pas_syscall_support_data syscall_support;
    pas_epoch_data epoch;
    pas_fast_tls thread_local_cache_fast_tls;
#if PAS_OS(DARWIN)
    pas_monotonic_time_data monotonic_time;
    pas_root* root_for_libmalloc_enumeration;
    struct pas_dyld_all_image_infos_64* all_image_infos;
#endif
};

PAS_API extern pas_common_sealable_static_data pas_common_sealable_static_data_instance;

PAS_END_EXTERN_C;

#endif /* LIBPAS_ENABLED */

#endif /* PAS_STATIC_DATA_PREFIX_H */
