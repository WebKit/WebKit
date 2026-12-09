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

#include <WebCore/EventTarget.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCObject.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

// Test-only GC-allocated EventTarget (GC DOM Phase 1, item B8): the GC referent of a
// GCMember<EventTarget> (Dynamic kind). Its EventTarget subobject is at offset 0, as
// GCMemberTraits<EventTarget> requires. In Phase 1 its JS wrapper does not inherit
// JSEventTarget (which is not a GC wrapper), so it is not dispatchable from JS. It derives from EventTarget,
// not ScriptWrappableEventTarget: a GC object is its own main-world wrapper (GC DOM Phase 3, spec §2.8).
// It reports pending activity as an ActiveDOMObject does (hasPendingActivity()), for the pending-activity
// constraint (Phase 3 R5). It is not an ActiveDOMObject: the generator asserts that a C++ ActiveDOMObject
// has an [ActiveDOMObject] IDL, which [GCAllocated] does not accept yet (item G2).
class GCTestEventTarget final : public EventTarget, public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestEventTarget);
public:
    using GCRootType = GCTestEventTarget;

    WEBCORE_TESTSUPPORT_EXPORT static Ref<GCTestEventTarget> create(const String& name = { });
    WEBCORE_TESTSUPPORT_EXPORT ~GCTestEventTarget();

    void ref() const { GCObject::ref(); }
    void deref() const { GCObject::deref(); }

    const String& name() const { return m_name; }

    using GCPrimaryWeakPtrBase = EventTarget;

    // As ActiveDOMObject::hasPendingActivity(); bound into s_gcTypeInfo.
    bool hasPendingActivity() const { return m_hasPendingActivity; }
    bool hasPendingActivityForTesting() const { return m_hasPendingActivity; }
    void setHasPendingActivityForTesting(bool value) { m_hasPendingActivity = value; }
    template<typename Visitor> void visitGCMembers(Visitor&) const { }

    WEBCORE_TESTSUPPORT_EXPORT static unsigned liveCount();

private:
    explicit GCTestEventTarget(const String& name);

    // EventTarget
    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::EventTarget; }
    ScriptExecutionContext* scriptExecutionContext() const final { return nullptr; }
    void refEventTarget() final { GCObject::ref(); }
    void derefEventTarget() final { GCObject::deref(); }
    void gcAllocatedEventTargetDidCreateWeakPtrImpl() const final { GCObject::weakPtrFactoryDidCreateImpl(); }

    String m_name;
    bool m_hasPendingActivity { false };
};

} // namespace WebCore
