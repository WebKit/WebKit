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

#if ENABLE(WEBDRIVER_BIDI)

#include "WebDriverBidiBackendDispatchers.h"
#include "WebDriverBidiProtocolObjects.h"
#include <wtf/CanMakeWeakPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/HashSet.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

class WebAutomationSession;

class BidiWebExtensionAgent final : public Inspector::BidiWebExtensionBackendDispatcherHandler, public CanMakeWeakPtr<BidiWebExtensionAgent>, public CanMakeCheckedPtr<BidiWebExtensionAgent> {
    WTF_MAKE_TZONE_ALLOCATED(BidiWebExtensionAgent);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(BidiWebExtensionAgent);
public:
    BidiWebExtensionAgent(WebAutomationSession&, Inspector::BackendDispatcher&);
    ~BidiWebExtensionAgent() override;

    void sessionWillEnd();

    // Inspector::BidiWebExtensionBackendDispatcherHandler methods.
    void install(Ref<JSON::Object>&& extensionData, Inspector::CommandCallback<Inspector::Protocol::BidiWebExtension::Extension>&&) override;
    void uninstall(const Inspector::Protocol::BidiWebExtension::Extension&, Inspector::CommandCallback<void>&&) override;

private:
    WeakPtr<WebAutomationSession> m_session;
    const Ref<Inspector::BidiWebExtensionBackendDispatcher> m_webExtensionDomainDispatcher;
    HashSet<String> m_installedExtensionIDs;
};

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
