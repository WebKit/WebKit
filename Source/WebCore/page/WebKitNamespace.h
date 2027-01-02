/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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

#if ENABLE(USER_MESSAGE_HANDLERS)

#include "LocalDOMWindowProperty.h"
#include <JavaScriptCore/ArrayBuffer.h>
#include <JavaScriptCore/Strong.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/Vector.h>

namespace JSC {
class JSGlobalObject;
class JSValue;
}

namespace WebCore {

class Node;
class UserContentProvider;
class UserMessageHandlersNamespace;
class WebKitBuffer;
class WebKitBufferNamespace;
class WebKitJSHandle;
class WebKitNodeSnapshot;

class WebKitNamespace : public LocalDOMWindowProperty, public RefCounted<WebKitNamespace> {
public:
    static Ref<WebKitNamespace> create(LocalDOMWindow& window, UserContentProvider& userContentProvider)
    {
        return adoptRef(*new WebKitNamespace(window, userContentProvider));
    }

    virtual ~WebKitNamespace();

    UserMessageHandlersNamespace* messageHandlers();
    NODELETE WebKitBufferNamespace& buffers() LIFETIME_BOUND;
    JSC::JSValue evaluateScript(JSC::JSGlobalObject&, const String& source, const String& url);
    Ref<WebKitJSHandle> createJSHandle(JSC::Strong<JSC::JSObject>);

    struct NodeSnapshotInit {
        bool deep { false };
    };
    ExceptionOr<Ref<WebKitNodeSnapshot>> createNodeSnapshot(Node&, NodeSnapshotInit&&);

    struct ResolvedFont {
        String familyName;
        String postScriptName;
        bool isWebFont { false };
        bool isSystemFont { false };
        RefPtr<JSC::ArrayBuffer> data;
        String sourceURL;
    };
    Vector<ResolvedFont> resolvedFontsForNode(Node&);

private:
    explicit WebKitNamespace(LocalDOMWindow&, UserContentProvider&);

    const Ref<UserMessageHandlersNamespace> m_messageHandlerNamespace;
    const Ref<WebKitBufferNamespace> m_buffers;
};

} // namespace WebCore

#endif // ENABLE(USER_MESSAGE_HANDLERS)
