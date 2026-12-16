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

#ifndef PAS_COMPACT_EXPENDABLE_MEMORY_INLINES_H
#define PAS_COMPACT_EXPENDABLE_MEMORY_INLINES_H

#include "pas_compact_expendable_memory.h"
#include "pas_static_data.h"

PAS_BEGIN_EXTERN_C;

static inline void pas_compact_expendable_memory_note_use(void* object, size_t size)
{
    pas_expendable_memory_note_use(
        &pas_congregation_static_data_instance.compact_expendable_memory.header.header, pas_congregation_static_data_instance.compact_expendable_memory.payload, object, size);
}

static PAS_ALWAYS_INLINE bool pas_compact_expendable_memory_touch(
    void* object, size_t size, pas_expendable_memory_touch_kind kind)
{
    switch (kind) {
    case pas_expendable_memory_touch_to_note_use:
        pas_compact_expendable_memory_note_use(object, size);
        return false;
    case pas_expendable_memory_touch_to_commit_if_necessary:
        return pas_compact_expendable_memory_commit_if_necessary(object, size);
    }
    PAS_ASSERT_NOT_REACHED();
    return false;
}

PAS_END_EXTERN_C;

#endif /* PAS_COMPACT_EXPENDABLE_MEMORY_INLINES_H */
