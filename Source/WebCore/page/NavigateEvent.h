/*
 * Copyright (C) 2023 Igalia S.L. All rights reserved.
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

#include "AbortController.h"
#include "AbortSignal.h"
#include "DOMFormData.h"
#include "Element.h"
#include "Event.h"
#include "EventInit.h"
#include "JSValueInWrappedObject.h"
#include "LocalDOMWindowProperty.h"
#include "NavigateEventIdentifier.h"
#include "NavigationDestination.h"
#include "NavigationInterceptHandler.h"
#include "NavigationNavigationType.h"
#include "NavigationPrecommitHandler.h"

namespace WebCore {

enum class InterceptionState : uint8_t {
    Intercepted,
    Committed,
    Scrolled,
    Finished,
};

enum class InterceptionHandlersDidFulfill : bool {
    No,
    Yes
};

enum class FocusDidChange : bool {
    No,
    Yes
};

class NavigateEvent final : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(NavigateEvent);
public:
    struct Init : EventInit {
        NavigationNavigationType navigationType { NavigationNavigationType::Push };
        Ref<NavigationDestination> destination;
        bool canIntercept { false };
        bool userInitiated { false };
        bool hashChange { false };
        Ref<AbortSignal> signal;
        RefPtr<DOMFormData> formData;
        String downloadRequest;
        JSC::JSValue info;
        bool hasUAVisualTransition { false };
        RefPtr<Element> sourceElement;
    };

    enum class NavigationFocusReset : bool {
        AfterTransition,
        Manual,
    };

    enum class NavigationScrollBehavior : bool {
        AfterTransition,
        Manual,
    };

    struct NavigationInterceptOptions {
        RefPtr<NavigationPrecommitHandler> precommitHandler;
        RefPtr<NavigationInterceptHandler> handler;
        std::optional<NavigationFocusReset> focusReset;
        std::optional<NavigationScrollBehavior> scroll;
    };

    static Ref<NavigateEvent> create(JSC::JSGlobalObject&, const AtomString& type, Init&&);
    static Ref<NavigateEvent> create(RefPtr<DOMWrapperWorld>&&, const AtomString& type, Init&&, AbortController*);

    NavigateEventIdentifier identifier() const { return m_identifier; }
    NavigationNavigationType navigationType() const { return m_navigationType; }
    void setNavigationType(NavigationNavigationType navigationType) { m_navigationType = navigationType; }
    bool canIntercept() const { return m_canIntercept; }
    bool userInitiated() const { return m_userInitiated; }
    bool hashChange() const { return m_hashChange; }
    bool hasUAVisualTransition() const { return m_hasUAVisualTransition; }
    NavigationDestination& destination() LIFETIME_BOUND { return m_destination; }
    AbortSignal& signal() LIFETIME_BOUND { return m_signal; }
    // GC threads: may run on a zeroed body, before the constructor has set m_signal.
    AbortSignal* signalForGCThread() const { return const_cast<AbortSignal*>(m_signal.ptrAllowingHashTableEmptyValue()); }
    DOMFormData* formData() LIFETIME_BOUND { return m_formData.get(); }
    String downloadRequest() { return m_downloadRequest; }
    NODELETE JSC::JSValue info();
    void setInfo(JSC::JSGlobalObject&, JSC::JSValue);
    JSValueInWrappedObject& infoWrapper() LIFETIME_BOUND { return m_info; }
    Element* sourceElement() LIFETIME_BOUND { return m_sourceElement.get(); }

    ExceptionOr<void> sharedChecks(Document&);
    ExceptionOr<void> intercept(Document&, NavigationInterceptOptions&&);
    ExceptionOr<void> scroll(Document&);

    bool wasIntercepted() const { return m_interceptionState.has_value(); }
    std::optional<InterceptionState> interceptionState() const { return m_interceptionState; }
    void setInterceptionState(InterceptionState interceptionState) { m_interceptionState = interceptionState; }

    void finish(Document&, InterceptionHandlersDidFulfill, FocusDidChange);

    Vector<Ref<NavigationInterceptHandler>>& handlers() LIFETIME_BOUND { return m_handlers; }
    Vector<Ref<NavigationPrecommitHandler>>& precommitHandlers() LIFETIME_BOUND { return m_precommitHandlers; }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        Event::visitGCMembers(visitor);
        m_sourceElement.visit(visitor, *this);
    }

private:
    NavigateEvent(JSC::JSGlobalObject&, const AtomString& type, Init&&, EventIsTrusted, AbortController*);
    NavigateEvent(RefPtr<DOMWrapperWorld>&&, const AtomString& type, Init&&, EventIsTrusted, AbortController*);

    void potentiallyProcessScrollBehavior(Document&);
    void processScrollBehavior(Document&);

    const NavigateEventIdentifier m_identifier { NavigateEventIdentifier::generate() };
    NavigationNavigationType m_navigationType;
    const Ref<NavigationDestination> m_destination;
    const Ref<AbortSignal> m_signal;
    const RefPtr<DOMFormData> m_formData;
    String m_downloadRequest;
    Vector<Ref<NavigationInterceptHandler>> m_handlers;
    Vector<Ref<NavigationPrecommitHandler>> m_precommitHandlers;
    JSValueInWrappedObject m_info;
    GCMember<Element> m_sourceElement;
    bool m_canIntercept { false };
    bool m_userInitiated { false };
    bool m_hashChange { false };
    bool m_hasUAVisualTransition { false };
    std::optional<InterceptionState> m_interceptionState;
    std::optional<NavigationFocusReset> m_focusReset;
    std::optional<NavigationScrollBehavior> m_scrollBehavior;
    const RefPtr<AbortController> m_abortController;
};

NODELETE WebCoreOpaqueRoot root(NavigateEvent*);

} // namespace WebCore
