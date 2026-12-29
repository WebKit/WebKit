/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "OpportunisticTaskScheduler.h"

#include "CommonVM.h"
#include "Document.h"
#include "GarbageCollectionController.h"
#include "IdleCallbackController.h"
#include "Page.h"
#include "Settings.h"
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <wtf/DataLog.h>
#include <wtf/Scope.h>
#include <wtf/SystemTracing.h>

namespace WebCore {

OpportunisticTaskScheduler::OpportunisticTaskScheduler(Page& page)
    : m_page(&page)
    , m_runLoopObserver(makeUniqueRef<RunLoopObserver>(RunLoopObserver::WellKnownOrder::OpportunisticTask, [weakThis = WeakPtr { this }] {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->runLoopObserverFired();
    }, RunLoopObserver::Type::Repeating))
{
}

OpportunisticTaskScheduler::~OpportunisticTaskScheduler() = default;

void OpportunisticTaskScheduler::rescheduleIfNeeded(MonotonicTime deadline)
{
    RefPtr page = m_page.get();
    if (page->isWaitingForLoadToFinish() || !page->isVisibleAndActive())
        return;

    auto hasIdleCallbacks = page->findMatchingLocalDocument([](const Document& document) {
        return document.hasPendingIdleCallback();
    });
    if (!hasIdleCallbacks && !page->settings().opportunisticSweepingAndGarbageCollectionEnabled())
        return;

    m_runloopCountAfterBeingScheduled = 0;
    m_didWaitForTimer = false;
    m_currentDeadline = deadline;
    m_runLoopObserver->invalidate();
    if (!m_runLoopObserver->isScheduled())
        m_runLoopObserver->schedule();
}

Ref<ImminentlyScheduledWorkScope> OpportunisticTaskScheduler::makeScheduledWorkScope(ImminentlyScheduledWorkScope::Source source)
{
    return ImminentlyScheduledWorkScope::create(*this, source);
}

void OpportunisticTaskScheduler::runLoopObserverFired()
{
    constexpr bool verbose = false;

    // Repeating observer avoids waking the run loop on each retry.
    auto stopObserving = makeScopeExit([&observer = m_runLoopObserver.get()] {
        observer.invalidate();
    });

    if (!m_currentDeadline)
        return;

#if USE(WEB_THREAD)
    if (WebThreadIsEnabled())
        return;
#endif

    if (!m_page) [[unlikely]]
        return;

    RefPtr page = m_page.get();
    if (page->isWaitingForLoadToFinish())
        return;

    if (!page->isVisibleAndActive())
        return;

    auto currentTime = ApproximateTime::now();
    auto remainingTime = m_currentDeadline.secondsSinceEpoch() - currentTime.secondsSinceEpoch();
    if (remainingTime < 0_ms)
        return;

    m_runloopCountAfterBeingScheduled++;

    // If an imminent timer (<= 1 ms delay) was scheduled more than 2 ms ago, don't wait for it
    // (e.g., its document may now be in the back/forward cache).
    static constexpr auto numRetriesWhileTimerIsImminent = 9;
    static constexpr auto maximumAgeOfImminentTimer = 2_ms;
    bool shouldWaitForTimer = hasImminentlyScheduledTimer()
        && m_runloopCountAfterBeingScheduled <= numRetriesWhileTimerIsImminent
        && currentTime - m_lastImminentlyScheduledTimerTime < maximumAgeOfImminentTimer;

    // A timer scheduled during the rendering update cannot fire until the update finishes, which
    // can take more than 2 ms.
    static constexpr auto numRetriesWhileTimerFromRenderingUpdateIsImminent = 3;
    static constexpr auto minimumRemainingTimeToWaitForTimerFromRenderingUpdate = 3_ms;
    bool shouldWaitForTimerFromRenderingUpdate = hasImminentlyScheduledTimerFromRenderingUpdate(*page)
        && m_runloopCountAfterBeingScheduled <= numRetriesWhileTimerFromRenderingUpdateIsImminent
        && remainingTime >= minimumRemainingTimeToWaitForTimerFromRenderingUpdate;

    if (shouldWaitForTimer || shouldWaitForTimerFromRenderingUpdate) {
        dataLogLnIf(verbose, "[OPPORTUNISTIC TASK] GaveUp: task waits for an imminent timer ", remainingTime, " ", m_runloopCountAfterBeingScheduled, " signpost:(", JSC::activeJSGlobalObjectSignpostIntervalCount.load(), ")");
        m_didWaitForTimer = true;
        stopObserving.release();
        return;
    }

    // Once waited-for timers fire, give the work they started a few turns before running the task.
    if (m_didWaitForTimer) {
        bool shouldRunTask = [&] {
            static constexpr auto numRetriesWhileScheduledWorkIsImminent = 9;
            if (hasImminentlyScheduledWork())
                return m_runloopCountAfterBeingScheduled > numRetriesWhileScheduledWorkIsImminent;

            static constexpr auto maxRetriesWhenScheduledWorkIsNotImminent = 4;
            if (m_runloopCountAfterBeingScheduled > maxRetriesWhenScheduledWorkIsNotImminent)
                return true;

            static constexpr auto desiredFractionOfRenderingInterval = 0.95;
            return remainingTime > desiredFractionOfRenderingInterval * page->preferredRenderingUpdateInterval();
        }();
        if (!shouldRunTask) {
            dataLogLnIf(verbose, "[OPPORTUNISTIC TASK] GaveUp: task gets rescheduled after waiting for a timer ", remainingTime, " ", m_runloopCountAfterBeingScheduled, " signpost:(", JSC::activeJSGlobalObjectSignpostIntervalCount.load(), ")");
            stopObserving.release();
            m_runLoopObserver->invalidate();
            m_runLoopObserver->schedule();
            return;
        }
    }

    stopObserving.release();
    m_runLoopObserver->invalidate();

    TraceScope tracingScope {
        PerformOpportunisticallyScheduledTasksStart,
        PerformOpportunisticallyScheduledTasksEnd,
        static_cast<uint64_t>(remainingTime.microseconds())
    };

    auto deadline = std::exchange(m_currentDeadline, MonotonicTime { });
    page->opportunisticallyRunIdleCallbacks(deadline);

    if (!page->settings().opportunisticSweepingAndGarbageCollectionEnabled()) {
        dataLogLnIf(verbose, "[OPPORTUNISTIC TASK] GaveUp: opportunistic sweep and GC is not enabled", " signpost:(", JSC::activeJSGlobalObjectSignpostIntervalCount.load(), ")");
        return;
    }

    page->performOpportunisticallyScheduledTasks(deadline);

    JSC::JSLockHolder locker(commonVM());
    JSC::sanitizeStackForVM(commonVM());
}

bool OpportunisticTaskScheduler::hasImminentlyScheduledTimerFromRenderingUpdate(const Page& page) const
{
    return m_timerScopesInRenderingUpdate && m_timerScopeRenderingUpdateTimestamp == page.lastRenderingUpdateTimestamp();
}

ImminentlyScheduledWorkScope::ImminentlyScheduledWorkScope(OpportunisticTaskScheduler& scheduler, Source source)
    : m_scheduler(&scheduler)
    , m_source(source)
{
    scheduler.m_imminentlyScheduledWorkCount++;
    if (source == Source::Timer) {
        scheduler.m_imminentlyScheduledTimerCount++;
        scheduler.m_lastImminentlyScheduledTimerTime = ApproximateTime::now();
        if (RefPtr page = scheduler.m_page) {
            m_renderingUpdateTimestamp = page->lastRenderingUpdateTimestamp();
            if (scheduler.m_timerScopeRenderingUpdateTimestamp != m_renderingUpdateTimestamp) {
                scheduler.m_timerScopeRenderingUpdateTimestamp = m_renderingUpdateTimestamp;
                scheduler.m_timerScopesInRenderingUpdate = 0;
            }
            scheduler.m_timerScopesInRenderingUpdate++;
        }
    }
}

ImminentlyScheduledWorkScope::~ImminentlyScheduledWorkScope()
{
    if (!m_scheduler)
        return;
    m_scheduler->m_imminentlyScheduledWorkCount--;
    if (m_source == Source::Timer) {
        m_scheduler->m_imminentlyScheduledTimerCount--;
        if (m_scheduler->m_timerScopesInRenderingUpdate && m_scheduler->m_timerScopeRenderingUpdateTimestamp == m_renderingUpdateTimestamp)
            m_scheduler->m_timerScopesInRenderingUpdate--;
    }
}

static bool isBusyForTimerBasedGC(JSC::VM& vm)
{
    bool isVisibleAndActive = false;
    bool hasPendingTasks = false;
    bool opportunisticSweepingAndGarbageCollectionEnabled = false;
    Page::forEachPage([&](auto& page) {
        if (page.isVisibleAndActive())
            isVisibleAndActive = true;
        if (page.isWaitingForLoadToFinish())
            hasPendingTasks = true;
        if (page.opportunisticTaskScheduler().hasImminentlyScheduledWork())
            hasPendingTasks = true;
        if (vm.deferredWorkTimer->hasImminentlyScheduledWork())
            hasPendingTasks = true;
        if (page.settings().opportunisticSweepingAndGarbageCollectionEnabled())
            opportunisticSweepingAndGarbageCollectionEnabled = true;
    });

    // If all pages are not visible, we do not care about this GC tasks. We should just run as requested.
    return opportunisticSweepingAndGarbageCollectionEnabled && isVisibleAndActive && hasPendingTasks;
}

OpportunisticTaskScheduler::FullGCActivityCallback::FullGCActivityCallback(JSC::Heap& heap)
    : Base(heap, JSC::Synchronousness::Sync)
    , m_vm(heap.vm())
    , m_runLoopObserver(createRunLoopObserver())
{
}

UniqueRef<RunLoopObserver> OpportunisticTaskScheduler::FullGCActivityCallback::createRunLoopObserver()
{
    // m_runLoopObserver is owned by this object and invalidated upon destruction so capturing this is safe.
    SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return makeUniqueRef<RunLoopObserver>(RunLoopObserver::WellKnownOrder::PostRenderingUpdate, [this] {
        JSC::JSLockHolder locker(m_vm);
        m_version = 0;
        m_deferCount = 0;
        Base::doCollection(m_vm);
    }, RunLoopObserver::Type::OneShot);
}

// We would like to keep FullGCActivityCallback::doCollection and EdenGCActivityCallback::doCollection separate
// since we would like to encode more and more different heuristics for them.
void OpportunisticTaskScheduler::FullGCActivityCallback::doCollection(JSC::VM& vm)
{
    constexpr Seconds delay { 100_ms };
    constexpr unsigned deferCountThreshold = 3;

    if (isBusyForTimerBasedGC(vm)) {
        if (!m_version || m_version != vm.heap.objectSpace().markingVersion()) {
            m_version = vm.heap.objectSpace().markingVersion();
            m_deferCount = 0;
            m_delay = delay;
            setTimeUntilFire(delay);
            return;
        }

        // deferredWorkTimer->hasImminentlyScheduledWork() typically means a wasm compilation is happening right now so we REALLY don't want to GC now.
        if (++m_deferCount < deferCountThreshold || vm.deferredWorkTimer->hasImminentlyScheduledWork()) {
            m_delay = delay;
            setTimeUntilFire(delay);
            return;
        }

        m_runLoopObserver->invalidate();
        m_runLoopObserver->schedule();
        return;
    }

    JSC::JSLockHolder locker(m_vm);
    m_version = 0;
    m_deferCount = 0;
    Base::doCollection(vm);
}

OpportunisticTaskScheduler::EdenGCActivityCallback::EdenGCActivityCallback(JSC::Heap& heap)
    : Base(heap, JSC::Synchronousness::Sync)
    , m_vm(heap.vm())
    , m_runLoopObserver(createRunLoopObserver())
{
}

UniqueRef<RunLoopObserver> OpportunisticTaskScheduler::EdenGCActivityCallback::createRunLoopObserver()
{
    // m_runLoopObserver is owned by this object and invalidated upon destruction so capturing this is safe.
    SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return makeUniqueRef<RunLoopObserver>(RunLoopObserver::WellKnownOrder::PostRenderingUpdate, [this] {
        JSC::JSLockHolder locker(m_vm);
        m_version = 0;
        m_deferCount = 0;
        Base::doCollection(m_vm);
    }, RunLoopObserver::Type::OneShot);
}

void OpportunisticTaskScheduler::EdenGCActivityCallback::doCollection(JSC::VM& vm)
{
    constexpr Seconds delay { 10_ms };
    constexpr unsigned deferCountThreshold = 5;

    if (isBusyForTimerBasedGC(vm)) {
        if (!m_version || m_version != vm.heap.objectSpace().edenVersion()) {
            m_version = vm.heap.objectSpace().edenVersion();
            m_deferCount = 0;
            m_delay = delay;
            setTimeUntilFire(delay);
            return;
        }

        // deferredWorkTimer->hasImminentlyScheduledWork() typically means a wasm compilation is happening right now so we REALLY don't want to GC now.
        if (++m_deferCount < deferCountThreshold || vm.deferredWorkTimer->hasImminentlyScheduledWork()) {
            m_delay = delay;
            setTimeUntilFire(delay);
            return;
        }

        m_runLoopObserver->invalidate();
        m_runLoopObserver->schedule();
        return;
    }

    JSC::JSLockHolder locker(m_vm);
    m_version = 0;
    m_deferCount = 0;
    Base::doCollection(m_vm);
}

} // namespace WebCore
