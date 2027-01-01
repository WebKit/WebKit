/*
 * Copyright (c) 2019-2020 Apple Inc. All rights reserved.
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

#ifndef PAS_IMMUTABLE_VECTOR_H
#define PAS_IMMUTABLE_VECTOR_H

#include "pas_compact_atomic_ptr.h"
#include "pas_utils.h"

PAS_BEGIN_EXTERN_C;

/* An immutable vector replaces its array each time it grows and never frees the old one, so every array it outgrows
   stays allocated for good. The arrays come from the immortal heap's overaligned chunk rather than its plain one: the
   plain chunk is carved from the part of the compact heap reservation that PAS_DEFINE_COMPACT_PTR can reach, which is
   the scarce part. The vector's own pointer is a compact atomic pointer, which reaches the whole reservation.

   Overaligned allocations are aligned to PAS_IMMUTABLE_VECTOR_ALIGNMENT bytes, so an array that isn't a multiple of
   that size wastes the rest. Capacities are therefore multiples of PAS_IMMUTABLE_VECTOR_CAPACITY_UNIT(type)
   elements: the first array holds one unit, and growing from c elements to (c + unit / 2) * 2 keeps it a multiple
   (for 4-byte elements: 4, 12, 28, 60, ... elements, which is 16, 48, 112, 240, ... bytes). */
#define PAS_IMMUTABLE_VECTOR_ALIGNMENT PAS_OVERALIGNED_COMPACT_PTR_ALIGN
#define PAS_IMMUTABLE_VECTOR_CAPACITY_UNIT(type) (PAS_IMMUTABLE_VECTOR_ALIGNMENT / sizeof(type))

#define PAS_IMMUTABLE_VECTOR_INITIALIZER \
    { .array = PAS_COMPACT_ATOMIC_PTR_INITIALIZER, .size = 0, .capacity = 0 }

/* If you want perf, you want segment_size to be a power of 2. */
#define PAS_DECLARE_IMMUTABLE_VECTOR(name, type) \
    struct name; \
    typedef struct name name; \
    \
    PAS_DEFINE_COMPACT_ATOMIC_PTR(type, name##_ptr); \
    \
    struct name { \
        name##_ptr array; /* behind this is a next pointer. */ \
        unsigned size; \
        unsigned capacity; \
    }; \
    \
    PAS_UNUSED static inline void name##_construct(name* vector) \
    { \
        pas_zero_memory(vector, sizeof(name)); \
    } \
    \
    PAS_UNUSED static inline void name##_append( \
        name* vector, type value, pas_lock_hold_mode heap_lock_hold_mode) \
    { \
        static const bool verbose = false; \
        \
        type* array; \
        \
        if (verbose) \
            pas_log("doing append, vector = %p.\n", vector); \
        \
        array = name##_ptr_load(&vector->array); \
        \
        if (vector->size >= vector->capacity) { \
            type* new_array; \
            size_t new_array_capacity; \
            \
            PAS_ASSERT(vector->size == vector->capacity); \
            \
            new_array_capacity = (vector->capacity + PAS_IMMUTABLE_VECTOR_CAPACITY_UNIT(type) / 2) * 2; \
            PAS_ASSERT(vector->size < new_array_capacity); \
            PAS_ASSERT(!(new_array_capacity * sizeof(type) % PAS_IMMUTABLE_VECTOR_ALIGNMENT)); \
            \
            new_array = (type*)pas_immortal_heap_allocate_with_alignment_and_heap_lock_hold_mode( \
                new_array_capacity * sizeof(type), PAS_IMMUTABLE_VECTOR_ALIGNMENT, \
                #name "/array", pas_object_allocation, \
                heap_lock_hold_mode); \
            \
            memcpy(new_array, array, vector->size * sizeof(type)); \
            pas_zero_memory(new_array + vector->size, \
                        (new_array_capacity - vector->size) * sizeof(type)); \
            pas_fence(); \
            \
            name##_ptr_store(&vector->array, new_array); \
            pas_fence(); \
            PAS_ASSERT((unsigned)new_array_capacity == new_array_capacity); \
            vector->capacity = (unsigned)new_array_capacity; \
            array = new_array; \
        } \
        \
        array[vector->size] = value; \
        pas_fence(); \
        vector->size++; \
        PAS_ASSERT(vector->size); \
    } \
    \
    PAS_UNUSED static inline type* name##_get_ptr(name* vector, size_t index) \
    { \
        return name##_ptr_load(&vector->array) + index; \
    } \
    \
    PAS_UNUSED static inline type name##_get(name* vector, size_t index) \
    { \
        return *name##_get_ptr(vector, index); \
    } \
    \
    struct pas_dummy

PAS_END_EXTERN_C;

#endif /* PAS_IMMUTABLE_VECTOR_H */

