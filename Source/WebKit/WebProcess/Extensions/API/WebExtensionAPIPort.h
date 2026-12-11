/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#include "JSWebExtensionAPIPort.h"
#include "Protected.h"
#include "WebExtensionAPIEvent.h"
#include "WebExtensionAPIObject.h"
#include "WebExtensionMessageSenderParameters.h"
#include "WebExtensionPortChannelIdentifier.h"
#include "WebPageProxyIdentifier.h"
#include <wtf/WeakPtr.h>

OBJC_CLASS NSDictionary;
OBJC_CLASS NSObject;
OBJC_CLASS NSString;

namespace WebKit {

class WebExtensionAPIPort : public WebExtensionAPIObject, public JSWebExtensionWrappable, public CanMakeWeakPtr<WebExtensionAPIPort> {
    WEB_EXTENSION_DECLARE_JS_WRAPPER_CLASS(WebExtensionAPIPort, port, port);

public:
#if PLATFORM(COCOA)
    using PortSet = HashSet<Ref<WebExtensionAPIPort>>;

    static PortSet get(WebExtensionPortChannelIdentifier);
    static void disconnectPortsForPage(WebPageProxyIdentifier);

    WebExtensionContentWorldType targetContentWorldType() const { return m_targetContentWorldType; }
    WebExtensionPortChannelIdentifier channelIdentifier() const { return *m_channelIdentifier; }
    std::optional<WebPageProxyIdentifier> owningPageProxyIdentifier() const { return m_owningPageProxyIdentifier; }
    const std::optional<WebExtensionMessageSenderParameters>& senderParameters() const LIFETIME_BOUND { return m_senderParameters; }

    void postMessage(WebFrame&, const WebExtensionMessage&, NSString **outExceptionString);
    void disconnect();
    void fireDisconnectEventIfNeeded();

    // Both ends of a port use the format its opener chose. Native ports always carry JSON.
    bool usesStructuredCloneMessageSerialization() const { return m_usesStructuredCloneMessageSerialization && targetContentWorldType() != WebExtensionContentWorldType::Native; }

    bool isDisconnected() const { return m_disconnected; }
#endif
    bool isQuarantined() const { return !m_channelIdentifier; }
    void setUsesStructuredCloneMessageSerialization(bool usesStructuredClone) { m_usesStructuredCloneMessageSerialization = usesStructuredClone; }

#if PLATFORM(COCOA)
    NSString *name();
    JSValueRef sender(JSContextRef);

    JSValue *error();
    void setError(JSContextRef, JSValueRef);

    WebExtensionAPIEvent& onMessage() LIFETIME_BOUND;
    WebExtensionAPIEvent& onDisconnect() LIFETIME_BOUND;

    virtual ~WebExtensionAPIPort()
    {
        // Don't fire the disconnect event, since this port is being finalized
        // and we can't call into JavaScript during garbage collection.
        m_disconnected = true;

        remove();
    }
#endif

private:
    friend class WebExtensionContextProxy;

    explicit WebExtensionAPIPort(WebExtensionAPIObject& parentObject, const String& name)
        : WebExtensionAPIObject(parentObject)
        , m_targetContentWorldType(WebExtensionContentWorldType::Main)
        , m_name(name)
    {
        ASSERT(isQuarantined());
    }

    explicit WebExtensionAPIPort(WebExtensionAPIObject& parentObject, WebPageProxyIdentifier owningPageProxyIdentifier, WebExtensionContentWorldType targetContentWorldType, const String& name)
        : WebExtensionAPIObject(parentObject)
        , m_targetContentWorldType(targetContentWorldType)
        , m_owningPageProxyIdentifier(owningPageProxyIdentifier)
        , m_channelIdentifier(WebExtensionPortChannelIdentifier::generate())
        , m_name(name)
    {
        add();
    }

    explicit WebExtensionAPIPort(WebExtensionContentWorldType contentWorldType, WebExtensionAPIRuntimeBase& runtime, WebExtensionContextProxy& context, WebPageProxyIdentifier owningPageProxyIdentifier, WebExtensionContentWorldType targetContentWorldType, const String& name)
        : WebExtensionAPIObject(contentWorldType, runtime, context)
        , m_targetContentWorldType(targetContentWorldType)
        , m_owningPageProxyIdentifier(owningPageProxyIdentifier)
        , m_channelIdentifier(WebExtensionPortChannelIdentifier::generate())
        , m_name(name)
    {
        add();
    }

    explicit WebExtensionAPIPort(WebExtensionAPIObject& parentObject, WebPageProxyIdentifier owningPageProxyIdentifier, WebExtensionContentWorldType targetContentWorldType, const String& name, const WebExtensionMessageSenderParameters& senderParameters)
        : WebExtensionAPIObject(parentObject)
        , m_targetContentWorldType(targetContentWorldType)
        , m_owningPageProxyIdentifier(owningPageProxyIdentifier)
        , m_channelIdentifier(WebExtensionPortChannelIdentifier::generate())
        , m_name(name)
        , m_senderParameters(senderParameters)
        , m_usesStructuredCloneMessageSerialization(senderParameters.usesStructuredCloneMessageSerialization)
    {
        add();
    }

    explicit WebExtensionAPIPort(WebExtensionAPIObject& parentObject, WebPageProxyIdentifier owningPageProxyIdentifier, WebExtensionContentWorldType targetContentWorldType, WebExtensionPortChannelIdentifier channelIdentifier, const String& name, const WebExtensionMessageSenderParameters& senderParameters)
        : WebExtensionAPIObject(parentObject)
        , m_targetContentWorldType(targetContentWorldType)
        , m_owningPageProxyIdentifier(owningPageProxyIdentifier)
        , m_channelIdentifier(channelIdentifier)
        , m_name(name)
        , m_senderParameters(senderParameters)
        , m_usesStructuredCloneMessageSerialization(senderParameters.usesStructuredCloneMessageSerialization)
    {
        add();
    }

    void add();
    void remove();

#if PLATFORM(COCOA)
    void fireMessageEventIfNeeded(const WebExtensionMessage&, bool userGesture);
#endif

    WebExtensionContentWorldType m_targetContentWorldType;
    Markable<WebPageProxyIdentifier> m_owningPageProxyIdentifier;
    Markable<WebExtensionPortChannelIdentifier> m_channelIdentifier;
    bool m_disconnected { false };

    String m_name;
    Protected<JSValueRef> m_error;
    const std::optional<WebExtensionMessageSenderParameters> m_senderParameters;
    bool m_usesStructuredCloneMessageSerialization { false };

    const RefPtr<WebExtensionAPIEvent> m_onMessage;
    const RefPtr<WebExtensionAPIEvent> m_onDisconnect;
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_WEB_EXTENSION(WebExtensionAPIPort, port);

#endif // ENABLE(WK_WEB_EXTENSIONS)
