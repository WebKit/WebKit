/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#if ENABLE(WK_WEB_EXTENSIONS)

#include "JSWebExtensionAPIEvent.h"
#include "JSWebExtensionWrappable.h"
#include "WebExtensionAPIObject.h"
#include "WebExtensionEventListenerType.h"
#include <wtf/WeakPtr.h>

OBJC_CLASS JSValue;

namespace WebKit {

struct JSListenerArgument {
    const String& argument;
    bool convertToJSON;
};

class WebExtensionAPIEvent : public WebExtensionAPIObject, public JSWebExtensionWrappable, public CanMakeWeakPtr<WebExtensionAPIEvent> {
    WEB_EXTENSION_DECLARE_JS_WRAPPER_CLASS(WebExtensionAPIEvent, event, event);

public:
    using ListenerVector = Vector<RefPtr<WebExtensionCallbackHandler>>;

    void invokeListeners();
#if PLATFORM(COCOA)
    void invokeListenersWithArgument(id argument);
    void invokeListenersWithArgument(id argument1, id argument2);
    void invokeListenersWithArgument(id argument1, id argument2, id argument3);
#endif
    void invokeListenersWithJSONArgument(const String& argument1);
    void invokeListenersWithJSONArgument(const String& argument1, const String& argument2);
    void invokeListenersWithJSArgument(JSListenerArgument argument1, JSListenerArgument argument2);

    template<typename T>
    void invokeListenersWithParametersArgument(T& argument)
    {
        if (m_listeners.isEmpty())
            return;

        // Copy the listeners since call() can trigger a mutation of the listeners.
        auto listenersCopy = m_listeners;

        for (RefPtr listener : listenersCopy) {
            // This is a safer cpp false positive (rdar://163760990).
            SUPPRESS_UNCOUNTED_ARG listener->call(toWebAPI(listener->globalContext(), argument));
        }
    }

    const ListenerVector& listeners() const LIFETIME_BOUND { return m_listeners; }

    void addListener(WebCore::FrameIdentifier, RefPtr<WebExtensionCallbackHandler>);
    void removeListener(WebCore::FrameIdentifier, RefPtr<WebExtensionCallbackHandler>);
    bool hasListener(RefPtr<WebExtensionCallbackHandler>);

    void removeAllListeners();
    void addListenersToContext(WebExtensionContextProxy&);

    virtual ~WebExtensionAPIEvent()
    {
        removeAllListeners();
    }

private:
    explicit WebExtensionAPIEvent(WebExtensionAPIObject& parentObject, WebExtensionEventListenerType type)
        : WebExtensionAPIObject(parentObject)
        , m_type(type)
    {
        setPropertyPath(toAPIString(type), &parentObject);
    }

    Markable<WebCore::FrameIdentifier> m_frameIdentifier;
    WebExtensionEventListenerType m_type;
    ListenerVector m_listeners;
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_WEB_EXTENSION(WebExtensionAPIEvent, event);

#endif // ENABLE(WK_WEB_EXTENSIONS)
