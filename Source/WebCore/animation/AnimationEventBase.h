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

#include <WebCore/Event.h>
#include <WebCore/GCMember.h>
#include <WebCore/WebAnimation.h>
#include <wtf/Markable.h>

namespace WebCore {

class AnimationEventBase : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(AnimationEventBase);
public:
    virtual ~AnimationEventBase();

    WebAnimation* animation() const LIFETIME_BOUND { return m_animation.get(); }
    std::optional<Seconds> scheduledTime() const { return m_scheduledTime; }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        Event::visitGCMembers(visitor);
        m_animation.visit(visitor, *this);
    }

protected:
    AnimationEventBase(enum EventInterfaceType, const AtomString&, WebAnimation*, std::optional<Seconds> scheduledTime);
    AnimationEventBase(enum EventInterfaceType, const AtomString&, EventInit&&, IsTrusted, RefPtr<WebAnimation>&&);

private:
    // Traced: WebAnimation is GC allocated. A pin would make an animation that references its event
    // (animation.lastEvent = event) immortal. A queued event (DocumentTimeline::m_pendingAnimationEvents,
    // a pin on the event) keeps its animation alive through this edge.
    GCMember<WebAnimation> m_animation;
    Markable<Seconds> m_scheduledTime;
};

} // namespace WebCore
