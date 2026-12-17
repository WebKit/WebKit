/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#if ENABLE(WEBDRIVER_BIDI)

#include "WebDriverBidiBackendDispatchers.h"
#include "WebDriverBidiFrontendDispatchers.h"
#include <JavaScriptCore/InspectorFrontendChannel.h>
#include <optional>
#include <wtf/Forward.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

class BidiBrowserAgent;
class BidiBrowsingContextAgent;
class BidiDigitalCredentialsAgent;
class BidiEmulationAgent;
class BidiInputAgent;
class BidiNetworkAgent;
class BidiPermissionsAgent;
class BidiScriptAgent;
class BidiSessionAgent;
class BidiStorageAgent;
class BidiWebExtensionAgent;
class WebAutomationSession;
class WebPageProxy;

class WebDriverBidiProcessor final : public Inspector::FrontendChannel {
    WTF_MAKE_TZONE_ALLOCATED(WebDriverBidiProcessor);
public:
    struct RemoteReference {
        String sharedId;
        String handle;
    };

    explicit WebDriverBidiProcessor(WebAutomationSession&);
    ~WebDriverBidiProcessor() override;

    void processBidiMessage(const String&);
    void sendBidiMessage(const String&);

    void sessionWillEnd();

    BidiBrowserAgent& browserAgent() const LIFETIME_BOUND { return m_browserAgent; }
    BidiBrowsingContextAgent& browsingContextAgent() const LIFETIME_BOUND { return m_browsingContextAgent; }
    BidiDigitalCredentialsAgent& digitalCredentialsAgent() const LIFETIME_BOUND { return m_digitalCredentialsAgent; }
    BidiEmulationAgent& emulationAgent() const LIFETIME_BOUND { return m_emulationAgent; }
    BidiInputAgent& inputAgent() const LIFETIME_BOUND { return m_inputAgent; }
    BidiNetworkAgent& networkAgent() const LIFETIME_BOUND { return m_networkAgent; }
    BidiScriptAgent& scriptAgent() const LIFETIME_BOUND { return m_scriptAgent; }

    // Inspector::FrontendChannel methods. Domain events sent via WebDriverBidi domain notifiers are packaged up
    // by FrontendRouter and are then sent back out-of-process via WebAutomationSession::sendBidiMessage().
    Inspector::FrontendChannel::ConnectionType connectionType() const override { return Inspector::FrontendChannel::ConnectionType::Local; };
    void sendMessageToFrontend(const String&) override;

    // Event entry points called from the owning WebAutomationSession.
    Inspector::BidiBrowsingContextFrontendDispatcher& browsingContextDomainNotifier() const LIFETIME_BOUND { return m_browsingContextDomainNotifier; }
    Inspector::BidiInputFrontendDispatcher& inputDomainNotifier() const LIFETIME_BOUND { return m_inputDomainNotifier; }
    Inspector::BidiLogFrontendDispatcher& logDomainNotifier() const LIFETIME_BOUND { return m_logDomainNotifier; }
    Inspector::BidiNetworkFrontendDispatcher& networkDomainNotifier() const LIFETIME_BOUND { return m_networkDomainNotifier; }
    Inspector::BidiScriptFrontendDispatcher& scriptDomainNotifier() const LIFETIME_BOUND { return m_scriptDomainNotifier; }

    bool eventIsEnabled(const String& eventName, const HashSet<String>& contexts);
    // Whether a subscription includes the event, in any browsing context.
    bool hasSubscriptionToEvent(const String& eventName) const;
    void emitEventIfEnabled(const String& eventName, const HashSet<String>& browsingContexts, NOESCAPE const Function<void()>&);

    // Shared parsing and validation helpers for the BiDi protocol.
    static std::optional<double> integerValue(const JSON::Value&, double minimum, double maximum);
    static std::optional<RemoteReference> parseRemoteReference(const JSON::Object&);
    static Inspector::CommandResult<void> validateSerializationOptions(const JSON::Object&);

private:
    WeakPtr<WebAutomationSession> m_session;

    const Ref<Inspector::FrontendRouter> m_frontendRouter;
    const Ref<Inspector::BackendDispatcher> m_backendDispatcher;

    const UniqueRef<BidiBrowserAgent> m_browserAgent;
    const Ref<BidiBrowsingContextAgent> m_browsingContextAgent;
    const UniqueRef<BidiDigitalCredentialsAgent> m_digitalCredentialsAgent;
    const UniqueRef<BidiEmulationAgent> m_emulationAgent;
    const UniqueRef<BidiInputAgent> m_inputAgent;
    const UniqueRef<BidiNetworkAgent> m_networkAgent;
    const UniqueRef<BidiPermissionsAgent> m_permissionsAgent;
    const UniqueRef<BidiScriptAgent> m_scriptAgent;
    const UniqueRef<BidiSessionAgent> m_sessionAgent;
    const UniqueRef<BidiStorageAgent> m_storageAgent;
    const UniqueRef<BidiWebExtensionAgent> m_webExtensionAgent;
    const UniqueRef<Inspector::BidiBrowsingContextFrontendDispatcher> m_browsingContextDomainNotifier;
    const UniqueRef<Inspector::BidiInputFrontendDispatcher> m_inputDomainNotifier;
    const UniqueRef<Inspector::BidiLogFrontendDispatcher> m_logDomainNotifier;
    const UniqueRef<Inspector::BidiNetworkFrontendDispatcher> m_networkDomainNotifier;
    const UniqueRef<Inspector::BidiScriptFrontendDispatcher> m_scriptDomainNotifier;
};

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
