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

#ifndef PAS_PREFAULT_SUPPLY_INLINES_H
#define PAS_PREFAULT_SUPPLY_INLINES_H

#include "pas_prefault_supply.h"

#if PAS_ENABLE_BMALLOC && PAS_ENABLE_MARKED_BLOCK

#include "pas_static_data.h"

PAS_BEGIN_EXTERN_C;

/* Withdraws the fault-in of allocation. Once this returns, the thread is not touching the
   allocation and never will. Takes no lock unless the thread is faulting in a chunk of it, and then
   waits for that chunk. The thread takes no other lock while finishing a chunk, so this may be called
   with the heap lock held, at the cost of holding it through the wait. */
static inline void pas_prefault_supply_cancel_fault_in(void* allocation)
{
    /* Pairs with the release decrement the thread makes once a chunk is done, so that seeing
       nothing active also means seeing the thread's last chunk as finished. */
    if (__atomic_load_n(&pas_chapter_static_data_instance.prefault_supply.num_active_fault_ins.value, __ATOMIC_ACQUIRE))
        pas_prefault_supply_cancel_fault_in_slow(allocation);
}

PAS_END_EXTERN_C;

#endif /* PAS_ENABLE_BMALLOC && PAS_ENABLE_MARKED_BLOCK */

#endif /* PAS_PREFAULT_SUPPLY_INLINES_H */
