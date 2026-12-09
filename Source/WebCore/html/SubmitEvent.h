/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include "Event.h"
#include "EventInit.h"
#include <WebCore/GCPersistent.h>
#include <wtf/Forward.h>

namespace WebCore {

class HTMLElement;

class SubmitEvent final : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(SubmitEvent);
public:
    struct Init : EventInit {
        GCPersistent<HTMLElement> submitter;
    };

    NODELETE static SubmitEvent& create(const AtomString& type, Init&&);
    NODELETE static SubmitEvent& create(HTMLElement* submitter);

    HTMLElement* submitter() const LIFETIME_BOUND;

    ~SubmitEvent();

    template<typename Visitor> void visitGCMembers(Visitor&) const;

private:
    SubmitEvent(const AtomString& type, Init&&);
    explicit SubmitEvent(HTMLElement* submitter);

    GCMember<HTMLElement> m_submitter;
};

template<typename Visitor>
void SubmitEvent::visitGCMembers(Visitor& visitor) const
{
    Event::visitGCMembers(visitor);
    m_submitter.visit(visitor, *this);
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENT(SubmitEvent)
