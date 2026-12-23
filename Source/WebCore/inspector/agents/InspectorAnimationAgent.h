/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#include "ComputedEffectTiming.h"
#include "InspectorWebAgentBase.h"
#include "Timer.h"
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorBackendDispatchers.h>
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <WebCore/GCWeak.h>
#include <wtf/CheckedPtr.h>
#include <wtf/Forward.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class AnimationEffect;
class Element;
class Event;
class KeyframeEffect;
class LocalFrame;
class ScriptExecutionContext;
class StyleOriginatedAnimation;
class WebAnimation;
class WeakPtrImplWithEventTargetData;

struct Styleable;

class InspectorAnimationAgent : public InspectorAgentBase, public Inspector::AnimationBackendDispatcherHandler, public CanMakeWeakPtr<InspectorAnimationAgent>, public CanMakeCheckedPtr<InspectorAnimationAgent> {
    WTF_MAKE_NONCOPYABLE(InspectorAnimationAgent);
    WTF_MAKE_TZONE_ALLOCATED(InspectorAnimationAgent);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(InspectorAnimationAgent);
public:
    OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(CanMakeCheckedPtr);

    ~InspectorAnimationAgent();

    // InspectorAgentBase
    void didCreateFrontendAndBackend();
    void willDestroyFrontendAndBackend(Inspector::DisconnectReason);

    // AnimationBackendDispatcherHandler
    Inspector::Protocol::ErrorStringOr<void> enable();
    Inspector::Protocol::ErrorStringOr<void> disable();
    Inspector::Protocol::ErrorStringOr<RefPtr<Inspector::Protocol::Animation::Effect>> requestEffect(const Inspector::Protocol::Animation::AnimationId&);
    Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::DOM::Styleable>> requestEffectTarget(const Inspector::Protocol::Animation::AnimationId&);
    Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::Runtime::RemoteObject>> resolveAnimation(const Inspector::Protocol::Animation::AnimationId&, const String& objectGroup);
    Inspector::Protocol::ErrorStringOr<void> startTracking();
    Inspector::Protocol::ErrorStringOr<void> stopTracking();

    // InspectorInstrumentation
    void willApplyKeyframeEffect(const Styleable&, KeyframeEffect&, const ComputedEffectTiming&);
    void didChangeStyleOriginatedAnimationPhase(StyleOriginatedAnimation&, AnimationEffectPhase previousPhase, AnimationEffectPhase);
    void didChangeWebAnimationName(WebAnimation&);
    void didSetWebAnimationEffect(WebAnimation&);
    void didChangeWebAnimationEffectTiming(WebAnimation&);
    void didChangeWebAnimationEffectTarget(WebAnimation&);
    void didCreateWebAnimation(WebAnimation&);
    void willDestroyWebAnimation(WebAnimation&);
    void frameNavigated(LocalFrame&);

protected:
    InspectorAnimationAgent(WebAgentContext&);

    virtual bool matchesCurrentContext(ScriptExecutionContext*) const = 0;
    virtual Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::DOM::Styleable>> pushStyleablePathToFrontend(const Styleable&) = 0;
    virtual Inspector::Protocol::DOM::NodeId pushStyleableElementToFrontend(const Styleable&) = 0;

private:
    NODELETE String findAnimationId(WebAnimation&);
    WebAnimation* assertAnimation(Inspector::Protocol::ErrorString&, const String& animationId);
    void bindAnimation(WebAnimation&, RefPtr<Inspector::Protocol::Console::StackTrace> backtrace);
    void animationBindingTimerFired();
    void unbindAnimation(const String& animationId);
    void boundAnimationDied(const Inspector::Protocol::Animation::AnimationId&);
    void trackedStyleOriginatedAnimationDied();
    void animationDestroyedTimerFired();
    void reset();

    void stopTrackingStyleOriginatedAnimation(StyleOriginatedAnimation&);
    void setTrackingUpdateDetails(Inspector::Protocol::Animation::TrackingUpdate&, const Styleable&, StyleOriginatedAnimation&);

    const UniqueRef<Inspector::AnimationFrontendDispatcher> m_frontendDispatcher;
    const Ref<Inspector::AnimationBackendDispatcher> m_backendDispatcher;

    const CheckedRef<Inspector::InjectedScriptManager> m_injectedScriptManager;

    // FIXME <https://webkit.org/b/303593>: Animation should not be destroyed before notifying this agent to unbind it.
    HashMap<Inspector::Protocol::Animation::AnimationId, GCWeak<WebAnimation, WeakPtrImplWithEventTargetData>> m_animationIdMap;

    GCWeakHashMap<WebAnimation, Ref<Inspector::Protocol::Console::StackTrace>, WeakPtrImplWithEventTargetData> m_animationsPendingBinding;
    Timer m_animationBindingTimer;

    Vector<Inspector::Protocol::Animation::AnimationId> m_removedAnimationIds;
    Timer m_animationDestroyedTimer;

    struct TrackedStyleOriginatedAnimationData {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(TrackedStyleOriginatedAnimationData);
        Inspector::Protocol::Animation::AnimationId trackingAnimationId;
        ComputedEffectTiming lastComputedTiming;
    };
    GCWeakHashMap<StyleOriginatedAnimation, UniqueRef<TrackedStyleOriginatedAnimationData>, WeakPtrImplWithEventTargetData> m_trackedStyleOriginatedAnimationData;

    GCWeakHashSet<WebAnimation, WeakPtrImplWithEventTargetData> m_animationsIgnoringEffectChanges;
    GCWeakHashSet<WebAnimation, WeakPtrImplWithEventTargetData> m_animationsIgnoringTargetChanges;
};

} // namespace WebCore
