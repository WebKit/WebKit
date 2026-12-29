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

#ifndef PAS_PREFAULT_SUPPLY_H
#define PAS_PREFAULT_SUPPLY_H

#include "pas_config.h"

/* The thread that fills the block supply below also serves the fault-ins, so the two are built
   together: blocks come from the marked block heap, and fault-ins are requested by bmalloc. */
#if PAS_ENABLE_BMALLOC != PAS_ENABLE_MARKED_BLOCK
#error "pas_prefault_supply needs PAS_ENABLE_BMALLOC and PAS_ENABLE_MARKED_BLOCK to agree"
#endif

#if PAS_ENABLE_BMALLOC && PAS_ENABLE_MARKED_BLOCK

#include "pas_condition.h"
#include "pas_lock.h"
#include "pas_thread.h"
#include "pas_utils.h"

PAS_BEGIN_EXTERN_C;

/* A supply of blocks that a helper thread has already written to, so that the thread taking one does
   not have to fault the memory in.

   This exists for JavaScriptCore's MarkedBlock: a heap that is ramping up asks for thousands of fresh
   blocks and pays a write fault for each one on the mutator thread. A block from here is an ordinary
   block of the marked block heap, and is freed the ordinary way; the only difference is which thread
   takes the fault.

   marked_block_heap_try_allocate takes from here, so clients never call into the supply to get a
   block. No blocks are kept ready until a client sets a nonzero target.

   Except for pas_prefault_supply_cancel_fault_in, nothing here may be called with the heap lock
   held, since each entrypoint sits on a path that allocates or frees. */

#define PAS_PREFAULT_SUPPLY_MAX_BLOCKS 64

/* What marked_block_heap_try_allocate does: a block that is prefaulted if the supply had one ready,
   and allocated the ordinary way if it did not or the supply is disabled. NULL means the allocation
   failed. */
PAS_API void* pas_prefault_supply_try_allocate(void);

/* Frees everything being held. */
PAS_API void pas_prefault_supply_scavenge(void);

/* How many blocks are ready right now. For tests. */
PAS_API unsigned pas_prefault_supply_block_count(void);

/* The same thread also faults in large allocations that have already been handed out, for a client
   that is about to write one from start to end: the client gets the memory at once and writes it
   while the thread faults the pages in ahead of it. Unlike the supply above, the pages are faulted
   in without being written, so the client may write the memory at any time.

   Allocations smaller than this are not faulted in, since waking the thread costs more than their
   faults. Every allocation at least this large is a large object, which every way of freeing or
   reallocating it reaches through pas_try_deallocate_known_large or pas_try_deallocate_pgm_large.
   Both withdraw the allocation's request before the memory goes back to the heap, because the thread
   reads the pages it faults in, and faulting in a range the heap has since decommitted would make it
   resident again behind the heap's back. So the client frees the allocation like any other, at any
   time. */
#define PAS_PREFAULT_SUPPLY_MIN_FAULT_IN_SIZE ((size_t)1 << 20)

/* Has the thread fault in allocation, which the caller has just allocated from any bmalloc heap and
   is about to write, if it is at least PAS_PREFAULT_SUPPLY_MIN_FAULT_IN_SIZE. */
PAS_API void pas_prefault_supply_request_fault_in(void* allocation, size_t size);

/* How many fault-ins are queued, plus one while the thread is faulting in a chunk. Read without a
   lock so that freeing a large object stays cheap when nothing is outstanding. The thread writes it
   on every chunk, so it is padded to a cache line of its own: otherwise each chunk would also evict
   whatever the linker happened to place next to it, from every core reading that. */
struct PAS_ALIGNED(64) pas_prefault_supply_active_fault_in_count {
    unsigned value;
};
typedef struct pas_prefault_supply_active_fault_in_count pas_prefault_supply_active_fault_in_count;

/* Advice only, so a fault-in that does not fit pushes out the oldest one, which is the one most
   likely to have been written already. */
#define PAS_PREFAULT_SUPPLY_MAX_FAULT_IN_REQUESTS 16

/* A cancellation runs on the free path of every large object, so it takes no lock unless it has
   to wait for a chunk. That works because the allocation it cancels cannot be queued again while it
   is being freed, so its slot can only go from holding it to free; and because a slot never moves,
   a scan cannot step over it. Everything else that writes a slot holds supply_lock. */
struct pas_prefault_supply_fault_in_request {
    /* Zero while the slot is free. Cleared by a cancellation without supply_lock, so every access
       is atomic. The rest of the slot is touched only under supply_lock. */
    uintptr_t allocation;
    uintptr_t begin;
    uintptr_t end;
    /* Order of arrival, which newest-first serving and oldest-first eviction go by. */
    uint64_t sequence;
};
typedef struct pas_prefault_supply_fault_in_request pas_prefault_supply_fault_in_request;

/* One struct rather than three objects because the layout is the point: num_blocks and demand_count
   are both written by every take and want one line between them. Separate objects cannot express
   that, since the compiler groups them by alignment rather than by which thread touches them.
   thread_is_running and take_found_supply_low ride along, being touched only on the slow path, under
   supply_lock. */
struct pas_prefault_supply_state {
    unsigned num_blocks;
    /* Counted rather than flagged: a flag has to be cleared, and a take landing next to the clear
       would be erased rather than merely late. Only ever compared against a snapshot taken one
       interval earlier, so it may wrap freely. */
    unsigned demand_count;
    bool thread_is_running;
    /* Set by a take that found the supply nearly empty, and cleared by the thread the next time it
       looks, which resumes refilling unless the thread is backing off. Both happen under
       supply_lock, so unlike a snapshot of demand_count it cannot miss a take that lands while the
       thread is starting or busy faulting in. */
    bool take_found_supply_low;
};
typedef struct pas_prefault_supply_state pas_prefault_supply_state;

/* Written by the thread on every chunk, so kept together, and apart from the read-mostly state the
   allocation and free paths load. */
struct PAS_ALIGNED(64) pas_prefault_supply_fault_in_chunk_state {
    /* The allocation whose chunk the thread is faulting in, or zero. Written only by the thread,
       while it holds chunk_lock. */
    uintptr_t allocation_being_faulted_in;

    /* Held by the thread while the OS faults in a chunk, so that a cancellation waiting for the
       chunk waits on a lock, which on Darwin lends the waiter's priority to the thread. Taken after
       supply_lock, never before it: the thread holds both while it claims a chunk. Nothing else is
       taken while it is held, which is what lets a cancellation wait for it with the heap lock held. */
    pas_lock chunk_lock;
};
typedef struct pas_prefault_supply_fault_in_chunk_state pas_prefault_supply_fault_in_chunk_state;

/* Everything the supply keeps. Clients set the fields in the first group; the rest is internal.
   The groups are laid out by which threads write them, so each written group starts a cache line
   of its own. */
struct pas_prefault_supply;
typedef struct pas_prefault_supply pas_prefault_supply;

struct pas_prefault_supply {
    /* Read-mostly: set once by a client or a test, and read by takes and large allocations. */

    /* How many blocks to keep ready, silently capped at PAS_PREFAULT_SUPPLY_MAX_BLOCKS, or zero to
       disable the supply. Must be set before the first marked_block_heap_try_allocate, and must not
       change afterwards. */
    unsigned target;

    /* How long the supply goes without anyone wanting a block before it hands the memory back. The
       thread exits once a whole interval also passes without a fault-in (see above), and a later take
       or fault-in starts a new one. */
    double idle_timeout_in_milliseconds;

    /* Makes the filling thread behave as if the heap were exhausted, so that a test can reach the
       standing-down path without running the machine out of memory. */
    bool allocation_should_fail_for_testing;

    /* Whether allocations ask for a fault-in at all. Set by a client that would rather keep the
       footprint down; read on every such allocation. */
    bool fault_in_is_enabled;

    /* Set once if the OS turns out not to support faulting in, after which requests are dropped. */
    bool fault_in_is_unsupported;

    /* On its own cache line, so that a taker claiming a slot does not also take away the line holding
       the counters the filler reads on every pass. */
    PAS_ALIGNED(64) void* slots[PAS_PREFAULT_SUPPLY_MAX_BLOCKS];

    PAS_ALIGNED(64) pas_prefault_supply_state supply_state;

    /* Written by every lock and unlock, so kept off supply_state's line. Everything after it up to
       fault_in_chunk_state is guarded by it, except as noted for fault_in_requests. */
    PAS_ALIGNED(64) pas_lock supply_lock;
    pas_condition supply_cond;

    pas_prefault_supply_fault_in_request fault_in_requests[PAS_PREFAULT_SUPPLY_MAX_FAULT_IN_REQUESTS];
    uint64_t next_fault_in_sequence;
    /* Compared against a snapshot like demand_count, so it may wrap. */
    unsigned fault_in_request_count;

    pas_prefault_supply_fault_in_chunk_state fault_in_chunk_state;

    pas_prefault_supply_active_fault_in_count num_active_fault_ins;
};

PAS_API extern pas_prefault_supply pas_prefault_supply_instance;

PAS_API void pas_prefault_supply_cancel_fault_in_slow(void* allocation);

/* Withdraws the fault-in of allocation. Once this returns, the thread is not touching the
   allocation and never will. Takes no lock unless the thread is faulting in a chunk of it, and then
   waits for that chunk. The thread takes no other lock while finishing a chunk, so this may be called
   with the heap lock held, at the cost of holding it through the wait. */
static inline void pas_prefault_supply_cancel_fault_in(void* allocation)
{
    /* Pairs with the release decrement the thread makes once a chunk is done, so that seeing
       nothing active also means seeing the thread's last chunk as finished. */
    if (__atomic_load_n(&pas_prefault_supply_instance.num_active_fault_ins.value, __ATOMIC_ACQUIRE))
        pas_prefault_supply_cancel_fault_in_slow(allocation);
}

/* Queues a fault-in of [base, base + size), which need not be a heap allocation. The caller cancels
   it with pas_prefault_supply_cancel_fault_in before unmapping the memory. */
PAS_API void pas_prefault_supply_request_fault_in_for_testing(void* base, size_t size);
/* How many fault-ins are waiting for the thread, which a cancellation brings to zero for its
   allocation before it returns. For tests. */
PAS_API unsigned pas_prefault_supply_queued_fault_in_count(void);
/* Whether a fault-in of allocation is waiting for the thread. For tests. */
PAS_API bool pas_prefault_supply_fault_in_is_queued_for_testing(void* allocation);

PAS_END_EXTERN_C;

#endif /* PAS_ENABLE_BMALLOC && PAS_ENABLE_MARKED_BLOCK */

#endif /* PAS_PREFAULT_SUPPLY_H */
