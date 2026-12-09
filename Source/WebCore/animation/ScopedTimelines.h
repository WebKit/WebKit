/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#pragma once

#include "CSSAnimation.h"
#include "GCPersistent.h"
#include "ScopedName.h"
#include "StyleNameScope.h"
#include "Styleable.h"
#include <wtf/CheckedRef.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/text/AtomStringHash.h>

namespace WebCore {

class ScrollTimeline;
class TimelineTrigger;
class WebAnimation;

// Resolves the names declared by elements and scoped by a `*-scope` property, such as `timeline-scope`
// and `trigger-scope`, to the entry the name refers to for a given CSS Animation. Entry is ScrollTimeline
// for the timelines declared with `scroll-timeline-name` and `view-timeline-name` and TimelineTrigger for
// the triggers declared with `timeline-trigger-name`. The behavior specific to each type of entry is
// defined by the ScopedTimelinesEntryTraits specializations in ScopedTimelines.cpp.
DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(ScopedTimelines);
template<typename Entry>
class ScopedTimelines : public CanMakeCheckedPtr<ScopedTimelines<Entry>> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(ScopedTimelines, ScopedTimelines);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ScopedTimelines);
public:
    explicit ScopedTimelines() = default;
    virtual ~ScopedTimelines();

    void unregisterNamedTimeline(const AtomString&, const Styleable&);
    void resolveScopedTimelineForAnimation(CSSAnimation&);
    void updateNamedTimelineMapForTimelineScope(const Style::NameScope&, const Styleable&);
    void updateTimelineForTimelineScope(const Ref<Entry>&, const AtomString&);
    void unregisterNamedTimelinesAssociatedWithElement(const Styleable&);
    void removePendingOperationsForCSSAnimation(const CSSAnimation&);
    bool isPendingTimelineAttachment(const WebAnimation&) const;
    virtual void documentDidResolveStyle();
    RefPtr<Entry> activeNamedTimelineForElement(const Style::ScopedName&, const Styleable&);
    // Changes whenever named timelines are registered, unregistered or scoped differently, which may
    // change what activeNamedTimelineForElement() returns.
    uint64_t namedTimelinesVersion() const { return m_namedTimelinesVersion; }
    void styleableWasRemoved(const Styleable&);

protected:
    virtual std::optional<Style::ScopedName> resolutionScopedNameForAnimation(const CSSAnimation&) const = 0;
    virtual void syncAnimationWithScopedTimelines(CSSAnimation&) const = 0;
    virtual void scopedTimelineWasResolvedForAnimation(CSSAnimation&, RefPtr<Entry>&&) const = 0;
    virtual bool isAwaitingScopedTimelineResolution(const CSSAnimation&) const;

    Vector<Ref<Entry>>& timelines(const AtomString&) LIFETIME_BOUND;
    void registerTimeline(Vector<Ref<Entry>>&, Ref<Entry>&&);
    void updateTimelineName(Entry&, const Style::ScopedName&);
    void forEachTimeline(NOESCAPE const Function<bool(Entry&)>&) const;
private:
    Vector<WeakStyleable> scopeElements(const Style::CustomIdent&);
    void updateCSSAnimationsAssociatedWithNamedTimeline(const AtomString&);
    void updateTimelinesForScope(Vector<Ref<Entry>>, const Styleable&);

    enum class AllowsDeferral : bool { No, Yes };
    void resolveScopedTimelineForAnimation(CSSAnimation&, AllowsDeferral);
    Element* relevantTimelineScopeElement(const AtomString&, const Styleable&);
    enum class CreatesInactiveTimeline : bool { No, Yes };
    RefPtr<Entry> timelineForElement(const Vector<Ref<Entry>>&, const Styleable&, Style::ScopeOrdinal targetTimelineScopeOrdinal, const Element*, CreatesInactiveTimeline = CreatesInactiveTimeline::Yes);
    RefPtr<Entry> scopedTimelineForElement(const Vector<Ref<Entry>>&, const Styleable&, const Element*, CreatesInactiveTimeline);
    RefPtr<Entry> inactiveTimeline(const AtomString&);
    void namedTimelinesDidChange() { ++m_namedTimelinesVersion; }

    using ScopeEntry = std::pair<Style::NameScope, WeakStyleable>;
    OrderedHashSet<GCPersistent<CSSAnimation>> m_cssAnimationsPendingAttachment;
    Vector<ScopeEntry> m_scopeEntries;
    HashMap<AtomString, Vector<Ref<Entry>>> m_nameToTimelineMap;
    HashSet<Ref<Entry>> m_removedTimelines;
    HashSet<AtomString> m_timelineNamesPendingAnimationUpdate;
    uint64_t m_namedTimelinesVersion { 0 };
};

// Both specializations are explicitly instantiated in ScopedTimelines.cpp.
extern template class ScopedTimelines<ScrollTimeline>;
extern template class ScopedTimelines<TimelineTrigger>;

} // namespace WebCore
