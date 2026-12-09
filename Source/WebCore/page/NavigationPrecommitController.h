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

#include "ScriptWrappable.h"
#include <wtf/Forward.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/WeakPtr.h>

namespace JSC {
class JSGlobalObject;
}

namespace WebCore {

class Document;
class NavigateEvent;
class NavigationInterceptHandler;
struct NavigationNavigateOptions;
template<typename> class ExceptionOr;

class NavigationPrecommitController final : public RefCounted<NavigationPrecommitController>, public ScriptWrappable {
    WTF_MAKE_TZONE_ALLOCATED(NavigationPrecommitController);
public:
    static Ref<NavigationPrecommitController> create(NavigateEvent& event) { return adoptRef(*new NavigationPrecommitController(event)); }
    ~NavigationPrecommitController();

    ExceptionOr<void> redirect(JSC::JSGlobalObject&, Document&, const String& url, NavigationNavigateOptions&&);
    ExceptionOr<void> addHandler(Document&, Ref<NavigationInterceptHandler>&&);

    // This may get called on a GC thread.
    NavigateEvent* event() const { return m_event.get(); }

private:
    explicit NavigationPrecommitController(NavigateEvent&);

    // The controller's lifetime is controlled by its JS wrapper, so it holds the (garbage-collected)
    // event weakly: a strong reference would be a pin, and JS can close a cycle through it.
    // JSNavigationPrecommitController::visitAdditionalChildrenInGCThread() marks the event's cell.
    WeakPtr<NavigateEvent> m_event;
};

} // namespace WebCore
