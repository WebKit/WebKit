/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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

#pragma once

#include "Document.h"
#include "FloatRect.h"
#include "IntersectionObserverCallback.h"
#include "IntersectionObserverMarginBox.h"
#include <wtf/Lock.h>
#include <wtf/ReducedResolutionSeconds.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakListHashSet.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace JSC {

class AbstractSlotVisitor;

}

namespace WebCore {

class ContainerNode;
class Document;
class Element;
class FrameView;
class IntersectionObserverEntry;

struct IntersectionObserverRegistration {
    WeakPtr<IntersectionObserver> observer;
    std::optional<size_t> previousThresholdIndex;
};

struct IntersectionObserverData {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(IntersectionObserverData);

    // IntersectionObservers for which the node that owns this IntersectionObserverData is the root.
    // An IntersectionObserver is only owned by a JavaScript wrapper. ActiveDOMObject::virtualHasPendingActivity
    // is overridden to keep this wrapper alive while the observer has ongoing observations.
    Vector<WeakPtr<IntersectionObserver>> observers;

    // IntersectionObserverRegistrations for which the node that owns this IntersectionObserverData is the target.
    Vector<IntersectionObserverRegistration> registrations;
};

enum class IncludeObscuredInsets : bool { No, Yes };

class IntersectionObserver : public RefCountedAndCanMakeWeakPtr<IntersectionObserver> {
    WTF_MAKE_TZONE_ALLOCATED(IntersectionObserver);
public:
    struct Init {
        std::optional<Variant<Ref<Element>, Ref<Document>>> root { };
        String rootMargin { };
        String scrollMargin;
        Variant<double, Vector<double>> threshold { };
    };

    static ExceptionOr<Ref<IntersectionObserver>> create(Document&, Ref<IntersectionObserverCallback>&&, Init&&, IncludeObscuredInsets = IncludeObscuredInsets::No);

    ~IntersectionObserver();

    // Local: root is in the same process as the observer.
    // Remote: root is in different process as the observer.
    // Only situation where this applies is an observer created in a cross-site frame,
    // where the top document and frame is of different origin.
    enum class Type : bool { Local, Remote };
    Type type() const { return m_type; }

    NODELETE Document* trackingDocument() const;
    // The document whose observer list holds this observer: trackingDocument() when the first target was
    // observed. GC DOM: held weakly, so it is null from the end of the GC that finds that document dead.
    Document* registeredDocument() const { return m_registeredDocument.get(); }

    ContainerNode* root() const { return m_root.get(); }
    String rootMargin() const;
    String scrollMargin() const;
    const IntersectionObserverMarginBox& rootMarginBox() const LIFETIME_BOUND { return m_rootMargin; }
    const IntersectionObserverMarginBox& scrollMarginBox() const LIFETIME_BOUND { return m_scrollMargin; }
    const Vector<double>& thresholds() const LIFETIME_BOUND { return m_thresholds; }
    Vector<Ref<Element>> observationTargets() const;
    bool hasObservationTargets() const
    {
        Locker locker { m_observationTargetsLock };
        return !m_observationTargets.computeIsEmpty();
    }
    NODELETE bool isObserving(const Element&) const;

    NODELETE void resetPreviousThresholdIndexForTarget(const Element&);

    void observe(Element&);
    void unobserve(Element&);
    void disconnect();

    struct TakenRecords {
        Vector<Ref<IntersectionObserverEntry>> records;
        Vector<Ref<Element>> pendingTargets;
    };
    TakenRecords takeRecords();

    void rootDestroyed();
    void rootDidMoveToNewDocument(Document&);

    enum class NeedNotify : bool { No, Yes };
    NeedNotify updateObservations(const Frame&);

    std::optional<ReducedResolutionSeconds> nowTimestamp() const;

    void appendQueuedEntry(Ref<IntersectionObserverEntry>&&);
    void notify();

    IntersectionObserverCallback& callbackConcurrently() LIFETIME_BOUND { return m_callback; }
    bool isReachableFromOpaqueRoots(JSC::AbstractSlotVisitor&) const;

private:
    IntersectionObserver(Document&, Ref<IntersectionObserverCallback>&&, ContainerNode* root, IntersectionObserverMarginBox&& parsedRootMargin, IntersectionObserverMarginBox&& parsedScrollMargin, Vector<double>&& thresholds, IncludeObscuredInsets);

    bool removeTargetRegistration(Element&);
    void removeAllTargets();
    void unregisterFromDocument();
    bool canBeObserved(const Element& target) const;

    Vector<Ref<Element>> takeTargetsWaitingForFirstObservation();
    Vector<Ref<Element>> takeAllTargets();

    bool hasPendingTargets() const
    {
        Locker locker { m_observationTargetsLock };
        return !m_pendingTargets.isEmpty();
    }

    bool hasTargetsWaitingForFirstObservation() const
    {
        Locker locker { m_observationTargetsLock };
        return !m_targetsWaitingForFirstObservation.isEmpty();
    }

    struct IntersectionObservationState {
        FloatRect rootBounds;
        // "Absolute" means in the absolute coordinate system of the target's frame.
        std::optional<FloatRect> absoluteIntersectionRect; // Only computed if intersecting.
        std::optional<FloatRect> absoluteTargetRect; // Only computed if first observation, or intersecting.
        std::optional<FloatRect> absoluteRootBounds; // Only computed if observationChanged.
        float intersectionRatio { 0 };
        size_t thresholdIndex { 0 };
        bool canComputeIntersection { false };
        bool isIntersecting { false };
        bool observationChanged { false };
    };

    enum class ApplyRootMargin : bool { No, Yes };
    IntersectionObservationState computeIntersectionState(const IntersectionObserverRegistration&, FrameView&, Element& target, ApplyRootMargin) const;

    Type m_type { Type::Local };

    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_implicitRootDocument;
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_registeredDocument;
    void targetDied();

    WeakPtr<ContainerNode, WeakPtrImplWithEventTargetData> m_root;
    IntersectionObserverMarginBox m_rootMargin;
    IntersectionObserverMarginBox m_scrollMargin;
    Vector<double> m_thresholds;
    const Ref<IntersectionObserverCallback> m_callback;

    mutable Lock m_observationTargetsLock;
    WeakListHashSet<Element, WeakPtrImplWithEventTargetData> m_observationTargets WTF_GUARDED_BY_LOCK(m_observationTargetsLock);
    Vector<Ref<Element>> m_pendingTargets WTF_GUARDED_BY_LOCK(m_observationTargetsLock);
    Vector<Ref<Element>> m_targetsWaitingForFirstObservation WTF_GUARDED_BY_LOCK(m_observationTargetsLock);
    // Entries of m_observationTargets, dead ones included, and death callbacks since the last removal of the dead
    // ones (targetDied()). Main thread.
    unsigned m_observationTargetEntryCount { 0 };
    unsigned m_targetDeathsSinceCleanup { 0 };
    // Targets that have a death callback that calls targetDied() (one per target).
    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_targetsWithDeathCallbacks;

    Vector<Ref<IntersectionObserverEntry>> m_queuedEntries;
    IncludeObscuredInsets m_includeObscuredInsets { IncludeObscuredInsets::No };
};

} // namespace WebCore
