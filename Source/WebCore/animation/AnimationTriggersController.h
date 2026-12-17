/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "ResolvableTimelineRange.h"
#include "ScopedTimelines.h"
#include "ScrollAxis.h"
#include "StyleNameScope.h"
#include "Styleable.h"
#include "TimelineTrigger.h"
#include <wtf/WeakHashMap.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakRef.h>

namespace WebCore {

class Document;
class ScrollableArea;
class WeakPtrImplWithEventTargetData;

namespace Style {
struct SingleAnimationTimeline;
}

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(AnimationTriggersController);
class AnimationTriggersController final : public ScopedTimelines {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(AnimationTriggersController, AnimationTriggersController);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(AnimationTriggersController);
public:
    explicit AnimationTriggersController(Document&);
    ~AnimationTriggersController() = default;

    void registerNamedTimeline(const Style::ScopedName&, const Styleable&, const Style::SingleAnimationTimeline& source, ResolvableTimelineRange&& activationRange, ResolvableTimelineRange&& activeRange);
    void addScriptOriginatedTrigger(TimelineTrigger&);

    void scrollableAreaDidScroll(const ScrollableArea&);
    void updateTriggers();
    void documentDidResolveStyle() final;
    void updateNamedTimelineMapForTriggerScope(const Style::NameScope&, const Styleable&);

private:
    std::optional<Style::ScopedName> resolutionScopedNameForAnimation(const CSSAnimation&) const override;
    void syncAnimationWithScopedTimelines(CSSAnimation&) const override;
    void scopedTimelineWasResolvedForAnimation(CSSAnimation&, RefPtr<ScrollTimeline>&&) const override;
    Vector<Ref<WebAnimation>> animationsAssociatedWithTimeline(ScrollTimeline&) const override;
    bool isAwaitingScopedTimelineResolution(const CSSAnimation&) const override;

    RefPtr<TimelineTrigger> triggerForTimeline(ScrollTimeline&) const;
    void forEachTrigger(NOESCAPE const Function<bool(TimelineTrigger&)>&) const;
    void resolveNamedSources();

    WeakRef<Document, WeakPtrImplWithEventTargetData> m_document;

    WeakHashMap<ScrollTimeline, Ref<TimelineTrigger>> m_triggers;
    WeakHashSet<TimelineTrigger> m_scriptOriginatedTriggers;
    WeakHashSet<TimelineTrigger> m_triggersPendingNamedSourceResolution;
    uint64_t m_namedTimelinesVersionForNamedSources { 0 };
};

} // namespace WebCore
