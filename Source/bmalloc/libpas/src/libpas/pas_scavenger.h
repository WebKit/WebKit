/*
 * Copyright (c) 2019-2022 Apple Inc. All rights reserved.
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

#ifndef PAS_SCAVENGER_H
#define PAS_SCAVENGER_H

#include "pas_utils.h"
#if PAS_OS(DARWIN)
#include <sys/qos.h>
#endif


PAS_BEGIN_EXTERN_C;

enum pas_scavenger_state {
    pas_scavenger_state_no_thread,
    pas_scavenger_state_polling,
    pas_scavenger_state_deep_sleep
};

typedef enum pas_scavenger_state pas_scavenger_state;

PAS_END_EXTERN_C;

#include "pas_condition.h"
#include "pas_lock.h"
#include "pas_thread.h"

PAS_BEGIN_EXTERN_C;

struct pas_scavenger_thread_data;
typedef struct pas_scavenger_thread_data pas_scavenger_thread_data;
struct pas_scavenger;
typedef struct pas_scavenger pas_scavenger;

/* Returns true if any work is still left to be done. */
typedef bool (*pas_scavenger_foreign_work_callback)(void*);

struct pas_scavenger_foreign_work_descriptor;
typedef struct pas_scavenger_foreign_work_descriptor pas_scavenger_foreign_work_descriptor;
struct pas_scavenger_foreign_work_data;
typedef struct pas_scavenger_foreign_work_data pas_scavenger_foreign_work_data;
#define PAS_SCAVENGER_MAX_FOREIGN_WORK_DESCRIPTORS 1

struct pas_scavenger_foreign_work_descriptor {
    pas_scavenger_foreign_work_callback func;
    void* userdata;
    uint32_t period_log2_ticks;
};

struct pas_scavenger_foreign_work_data {
    pas_lock lock; /* Only guards writes. */
    pas_scavenger_foreign_work_descriptor descriptors[PAS_SCAVENGER_MAX_FOREIGN_WORK_DESCRIPTORS];
    int next_open_descriptor;
};

/* Holds data that needs to be initialized somehow. */
struct pas_scavenger_thread_data {
    pas_lock lock;
    pas_condition cond;
    pas_scavenger_foreign_work_data foreign_work;
};

#if PAS_OS(DARWIN)
/* It's legal to set this anytime. */
PAS_API void pas_scavenger_set_requested_qos_class(qos_class_t);
#endif

typedef void (*pas_scavenger_activity_callback)(void);

struct pas_scavenger {
    /* These are available for testing and debugging only. */
    bool is_enabled;
    bool eligibility_notification_has_been_deferred;
    pas_scavenger_state current_state;
    unsigned should_suspend_count;
    pas_scavenger_thread_data* thread_data;

    /* It's generally not a good idea to mess with these settings, but you an do, at any time. */
    double deep_sleep_timeout_in_milliseconds; /* How long to sleep before shutting the thread down. */
    double period_in_milliseconds; /* How long to sleep between scavenges. */
    uint64_t max_epoch_delta; /* How much to subtract from the current epoch to compute the max
                                 epoch. */

    /* This gets called when the scavenger thread has started. */
    pas_scavenger_activity_callback did_start_callback;

    /* This gets called anytime the scavenger takes some pages and is about to consider sleeping.
       It's called from the scavenger thread with no locks held. */
    pas_scavenger_activity_callback completion_callback;

    /* This gets called when the scavenger thread is about to shut down.  It's called from the
       scavenger thread with no locks held. */
    pas_scavenger_activity_callback will_shut_down_callback;

    /* Internal. */
    bool is_shut_down_enabled;
    uint32_t tick_count;
#if PAS_OS(DARWIN)
    /* Accessed with __atomic builtins, since this header is also included from C++. */
    qos_class_t requested_qos_class;
#endif
};

PAS_API extern pas_scavenger pas_scavenger_instance;

/* If successful, arranges for the scavenger to call the callback
 * with userdata as an argument. The scavenger will try to call it
 * approximately once per the specified period, but no faster than once every
 * pas_scavenger_instance.period_in_milliseconds ms.
 * This callback will only be called from the scavenger thread with no locks
 * held.
 * At most PAS_SCAVENGER_MAX_FOREIGN_WORK_DESCRIPTORS can be installed.
 * Returns false if the callback could not be installed. */
PAS_API bool pas_scavenger_try_install_foreign_work_callback(
    pas_scavenger_foreign_work_callback callback,
    uint32_t period_log2_ms,
    void* userdata);


/* This defers an eligibility notification. */
PAS_API bool pas_scavenger_did_create_eligible(void);

/* This executes an eligibility notification if there was one. */
PAS_API void pas_scavenger_notify_eligibility_if_needed(void);

PAS_API void pas_scavenger_suspend(void);
PAS_API void pas_scavenger_resume(void);

PAS_API void pas_scavenger_clear_all_non_tlc_caches(void);
PAS_API void pas_scavenger_clear_all_caches_except_remote_tlcs(void);
PAS_API void pas_scavenger_clear_all_caches(void);
PAS_API void pas_scavenger_decommit_expendable_memory(void);
PAS_API void pas_scavenger_fake_decommit_expendable_memory(void); /* Useful for testing. */
PAS_API size_t pas_scavenger_decommit_free_memory(void);

PAS_API void pas_scavenger_run_synchronously_now(void);

typedef enum {
    pas_scavenger_invalid_synchronous_operation_kind,
    pas_scavenger_clear_all_non_tlc_caches_kind,
    pas_scavenger_clear_all_caches_except_remote_tlcs_kind,
    pas_scavenger_clear_all_caches_kind,
    pas_scavenger_decommit_expendable_memory_kind,
    pas_scavenger_decommit_free_memory_kind,
    pas_scavenger_run_synchronously_now_kind
} pas_scavenger_synchronous_operation_kind;

PAS_API void pas_scavenger_perform_synchronous_operation(
    pas_scavenger_synchronous_operation_kind kind);

/* This is for debugging purpose only. */
PAS_API void pas_scavenger_disable_shut_down(void);

PAS_END_EXTERN_C;

#endif /* PAS_SCAVENGER_H */

