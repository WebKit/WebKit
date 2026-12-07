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

#include "ProcessThrottler.h"

#include <WebCore/ProcessIdentifier.h>
#include <wtf/RunLoop.h>

namespace WebKit {

class ProcessActivityGroup;
class WebProcessProxy;

class ProcessActivityGroupContext
: public CanMakeWeakPtr<ProcessActivityGroupContext>
, public CanMakeCheckedPtr<ProcessActivityGroupContext> {
    WTF_MAKE_TZONE_ALLOCATED(ProcessActivityGroupContext);
    WTF_MAKE_NONCOPYABLE(ProcessActivityGroupContext);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ProcessActivityGroupContext);
public:
    ProcessActivityGroupContext();
    virtual ~ProcessActivityGroupContext();

    Ref<ProcessActivityGroup> foregroundProcessActivityGroup(ASCIILiteral name, std::optional<Seconds> timeout = std::nullopt);
    Ref<ProcessActivityGroup> backgroundProcessActivityGroup(ASCIILiteral name, std::optional<Seconds> timeout = std::nullopt);

    virtual Vector<Ref<WebProcessProxy>> activityTargets();

    void didAddActivityTarget(WebProcessProxy&);
    void activityTargetsDidChange();
    Vector<Ref<ProcessActivityGroup>> processDidLoseActivities(WebProcessProxy&);

    void addProcessActivityGroup(ProcessActivityGroup&);
    void removeProcessActivityGroup(ProcessActivityGroup&);

private:
    WeakHashSet<ProcessActivityGroup> m_processActivityGroups;
};

class ProcessActivityGroup : public RefCountedAndCanMakeWeakPtr<ProcessActivityGroup> {
    WTF_MAKE_TZONE_ALLOCATED(ProcessActivityGroup);
    WTF_MAKE_NONCOPYABLE(ProcessActivityGroup);
public:
    static Ref<ProcessActivityGroup> create(ProcessActivityGroupContext&, ASCIILiteral name, ProcessThrottlerActivityType, std::optional<Seconds> timeout);

    ~ProcessActivityGroup();

    void addActivityForTarget(WebProcessProxy&);
    void updateTargets(const Vector<Ref<WebProcessProxy>>&);

    bool isValid() const { return m_isValid; }
    void markInvalid();
    void invalidate();
    bool hasInvalidActivityForProcess(WebCore::ProcessIdentifier) const;
    bool hasActivityForProcess(WebCore::ProcessIdentifier identifier) const { return m_activities.contains(identifier); }

    // Adjusts the timeout relative to when the group was created.
    void setTimeout(Seconds);

    unsigned processActivityGroupSizeForTesting() const { return m_activities.size(); }

private:
    ProcessActivityGroup(ProcessActivityGroupContext&, ASCIILiteral name, ProcessThrottlerActivityType, std::optional<Seconds> timeout);

    Ref<ProcessThrottler::Activity> createActivity(WebProcessProxy&);
    void activityTimedOut();

    WeakPtr<ProcessActivityGroupContext> m_context;
    ASCIILiteral m_name;
    ProcessThrottlerActivityType m_type;
    HashMap<WebCore::ProcessIdentifier, Ref<ProcessThrottlerActivity>> m_activities;
    RunLoop::Timer m_timer;
    std::optional<Seconds> m_timeout;
    MonotonicTime m_startTime;
    bool m_isValid { true };
};

}
