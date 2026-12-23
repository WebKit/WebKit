/*
 * Copyright (C) 2019 Igalia S.L.
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#include "ResizeObserver.h"

#include "ContextDestructionObserverInlines.h"
#include "Element.h"
#include "GCFinalization.h"
#include "GCRootedMalloc.h"
#include "InspectorInstrumentation.h"
#include "JSNodeCustom.h"
#include "JSResizeObserverEntry.h"
#include "Logging.h"
#include "ResizeObserverEntry.h"
#include "ResizeObserverOptions.h"
#include "WebCoreOpaqueRootInlines.h"
#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(ResizeObserverEntry);

Ref<ResizeObserver> ResizeObserver::create(Document& document, Ref<ResizeObserverCallback>&& callback)
{
    return adoptRef(*new ResizeObserver(document, { WTF::move(callback) }));
}

Ref<ResizeObserver> ResizeObserver::createNativeObserver(Document& document, NativeResizeObserverCallback&& nativeCallback)
{
    return adoptRef(*new ResizeObserver(document, { WTF::move(nativeCallback) }));
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(ResizeObserver);

ResizeObserver::ResizeObserver(Document& document, JSOrNativeResizeObserverCallback&& callback)
    : m_document(document)
    , m_JSOrNativeCallback(WTF::move(callback))
{
}

ResizeObserver::~ResizeObserver()
{
    disconnect();
    if (auto* document = m_document.get())
        document->removeResizeObserver(*this);
}

void ResizeObserver::observeInternal(Element& target, const ResizeObserverBoxOptions boxOptions)
{
    ASSERT(!m_JSOrNativeCallback.valueless_by_exception());

    if (RefPtr existingObservation = m_observationMap.get(target)) {
        // The spec suggests unconditionally unobserving here, but that causes a test failure:
        // https://github.com/web-platform-tests/wpt/issues/30708
        if (existingObservation->observedBox() == boxOptions)
            return;

        // This removes target from m_observations/m_observationMap.
        unobserve(target);
    }

    if (m_targetsWithDeathCallbacks.add(target).isNewEntry) {
        runAfterDeath(target, [weakThis = WeakPtr { *this }] {
            if (RefPtr observer = weakThis)
                observer->targetDied();
        });
    }

    Ref newObservation = ResizeObservation::create(target, boxOptions);
    {
        auto addResult = m_observationMap.add(target, newObservation);

        // Can't have an existing entry. Either target has never been observed, or it was
        // previously observed then unobserved (see above)
        ASSERT_UNUSED(addResult, addResult.isNewEntry);
    }

    auto& observerData = target.ensureResizeObserverData();
    observerData.observers.add(*this);
    m_observations.add(WTF::move(newObservation));

    // Per the specification, we should dispatch at least one observation for the target. For this reason, we make sure to keep the
    // target alive until this first observation. This, in turn, will keep the ResizeObserver's JS wrapper alive via
    // isReachableFromOpaqueRoots(), so the callback stays alive.
    {
        Locker locker { m_observationTargetsLock };
        m_targetsWaitingForFirstObservation.append(target);
    }

    if (auto* document = m_document.get(); document && isJSCallback()) {
        document->addResizeObserver(*this);
        document->scheduleRenderingUpdate(RenderingUpdateStep::ResizeObservations);
    }
}

// https://drafts.csswg.org/resize-observer/#dom-resizeobserver-observe
void ResizeObserver::observe(Element& target, const ResizeObserverOptions& options)
{
    observeInternal(target, options.box);
}

void ResizeObserver::observe(Element& target)
{
    observeInternal(target, ResizeObserverBoxOptions::ContentBox);
}

// https://drafts.csswg.org/resize-observer/#dom-resizeobserver-unobserve
void ResizeObserver::unobserve(Element& target)
{
    if (!removeTarget(target))
        return;

    removeObservation(target);
}

// https://drafts.csswg.org/resize-observer/#dom-resizeobserver-disconnect
void ResizeObserver::disconnect()
{
    removeAllTargets();
}

void ResizeObserver::targetDied()
{
    {
        Locker locker { m_observationTargetsLock };
        m_targetsWaitingForFirstObservation.removeAllMatching([](auto& pendingTarget) {
            return !pendingTarget;
        });
    }
    m_observationMap.removeNullReferences();
    m_observations.removeIf([](auto& observation) {
        return !observation->target();
    });
}

size_t ResizeObserver::gatherObservations(size_t deeperThan)
{
    m_hasSkippedObservations = false;
    size_t minObservedDepth = maxElementDepth();
    for (Ref observation : m_observations) {
        if (auto currentSizes = observation->elementSizeChanged()) {
            size_t depth = observation->targetElementDepth();
            if (depth > deeperThan) {
                observation->updateObservationSize(*currentSizes);

                LOG_WITH_STREAM(ResizeObserver, stream << "ResizeObserver " << this << " gatherObservations - recording observation " << observation.get());

                m_activeObservations.append(observation.get());
                {
                    Locker locker { m_observationTargetsLock };
                    m_activeObservationTargets.append(*observation->target());
                }
                minObservedDepth = std::min(depth, minObservedDepth);
            } else
                m_hasSkippedObservations = true;
        }
    }
    return minObservedDepth;
}

void ResizeObserver::deliverObservations()
{
    LOG_WITH_STREAM(ResizeObserver, stream << "ResizeObserver " << this << " deliverObservations");

    auto entries = WTF::compactMap(m_activeObservations, [](auto& observation) -> std::optional<GCPersistent<ResizeObserverEntry>> {
        auto* target = observation->target();
        ASSERT(target); // The target is supposed to be kept alive via `m_activeObservationTargets` and JSResizeObserver::visitAdditionalChildrenInGCThread().
        if (!target)
            return std::nullopt;
        return GCPersistent<ResizeObserverEntry> { ResizeObserverEntry::create(*target, observation->computeContentRect(), observation->borderBoxSize(), observation->contentBoxSize()) };
    });
    m_activeObservations.shrink(0);

    // It is important since m_activeObservationTargets / m_targetsWaitingForFirstObservation will get cleared and
    // thus JSResizeObserver::visitAdditionalChildrenInGCThread() won't be able to visit them on a GC thread.
    GCRootedVector<Element*> activeObservationTargets;
    GCRootedVector<Element*> targetsWaitingForFirstObservation;
    {
        Locker locker { m_observationTargetsLock };
        activeObservationTargets.reserveInitialCapacity(m_activeObservationTargets.size());
        for (auto& weakTarget : m_activeObservationTargets) {
            auto* target = weakTarget.get();
            ASSERT(target); // Targets are supposed to be kept alive via JSResizeObserver::visitAdditionalChildrenInGCThread().
            if (target)
                activeObservationTargets.append(target);
        }
        m_activeObservationTargets = { };
        targetsWaitingForFirstObservation.reserveInitialCapacity(m_targetsWaitingForFirstObservation.size());
        for (auto& weakTarget : m_targetsWaitingForFirstObservation) {
            auto* target = weakTarget.get();
            ASSERT(target); // Targets are supposed to be kept alive via JSResizeObserver::visitAdditionalChildrenInGCThread().
            if (target)
                targetsWaitingForFirstObservation.append(target);
        }
        m_targetsWaitingForFirstObservation = { };
    }

    if (isNativeCallback()) {
        std::get<NativeResizeObserverCallback>(m_JSOrNativeCallback)(entries, *this);
        return;
    }

    // FIXME: The JSResizeObserver wrapper should be kept alive as long as the resize observer can fire events.
    ASSERT(isJSCallback());
    auto jsCallback = std::get<Ref<ResizeObserverCallback>>(m_JSOrNativeCallback);
    ASSERT(jsCallback->hasCallback());
    if (!jsCallback->hasCallback())
        return;

    RefPtr context = jsCallback->scriptExecutionContext();
    if (!context)
        return;

    InspectorInstrumentation::willFireObserverCallback(*context, "ResizeObserver"_s);
    jsCallback->invoke(*this, entries, *this);
    InspectorInstrumentation::didFireObserverCallback(*context);
}

bool ResizeObserver::isReachableFromOpaqueRoots(JSC::AbstractSlotVisitor& visitor) const
{
    for (auto& observation : m_observations) {
        if (SUPPRESS_UNCOUNTED_LOCAL auto* target = observation->target(); isGCNodeMarked(visitor, target))
            return true;
    }

    Locker locker { m_observationTargetsLock };

    // Cannot borrow on the GC thread.
    for (SUPPRESS_UNBORROWED_LOCAL const auto& weakTarget : m_activeObservationTargets) {
        SUPPRESS_UNCOUNTED_LOCAL auto* target = weakTarget.get();
        if (isGCNodeMarked(visitor, target))
            return true;
    }
    // Cannot borrow on the GC thread.
    for (SUPPRESS_UNBORROWED_LOCAL const auto& weakTarget : m_targetsWaitingForFirstObservation) {
        if (SUPPRESS_UNCOUNTED_LOCAL auto* element = weakTarget.get(); isGCNodeMarked(visitor, element))
            return true;
    }
    return false;
}

bool ResizeObserver::removeTarget(Element& target)
{
    auto* observerData = target.resizeObserverDataIfExists();
    if (!observerData)
        return false;

    auto& observers = observerData->observers;
    return observers.remove(this);
}

void ResizeObserver::removeAllTargets()
{
    for (auto& observation : m_observations) {
        auto* target = observation->target();
        if (!target)
            continue;
        bool removed = removeTarget(*target);
        ASSERT_UNUSED(removed, removed);
    }
    {
        Locker locker { m_observationTargetsLock };
        m_activeObservationTargets.clear();
        m_targetsWaitingForFirstObservation.clear();
    }
    m_activeObservations.clear();
    m_observations.clear();
    m_observationMap.clear();
}

bool ResizeObserver::removeObservation(const Element& target)
{
    {
        Locker locker { m_observationTargetsLock };
        m_targetsWaitingForFirstObservation.removeFirstMatching([&target](auto& pendingTarget) {
            return pendingTarget.get() == &target;
        });
    }
    RefPtr observation = m_observationMap.take(target);
    if (!observation)
        return false;
    m_observations.remove(observation);
    return true;
}

bool ResizeObserver::isJSCallback()
{
    return std::holds_alternative<Ref<ResizeObserverCallback>>(m_JSOrNativeCallback);
}

bool ResizeObserver::isNativeCallback()
{
    return std::holds_alternative<NativeResizeObserverCallback>(m_JSOrNativeCallback);
}

ResizeObserverCallback* ResizeObserver::callbackConcurrently()
{
    return WTF::switchOn(m_JSOrNativeCallback,
        [](const Ref<ResizeObserverCallback>& jsCallback) -> ResizeObserverCallback* {
            return jsCallback.ptr();
        },
        [](const NativeResizeObserverCallback&) -> ResizeObserverCallback* {
            return nullptr;
        }
    );
}

void ResizeObserver::resetObservationSize(Element& target)
{
    if (RefPtr observation = m_observationMap.get(target))
        observation->resetObservationSize();
}

} // namespace WebCore
