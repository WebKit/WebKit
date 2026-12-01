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
#include <WebCore/PermissionName.h>
#include <WebCore/PermissionState.h>
#include <WebCore/SecurityOriginData.h>
#include <wtf/HashMap.h>
#include <wtf/WeakPtr.h>

namespace WebKit {

class WebAutomationSession;

class BidiPermissionsAgent final : public Inspector::BidiPermissionsBackendDispatcherHandler {
    WTF_MAKE_TZONE_ALLOCATED(BidiPermissionsAgent);
public:
    BidiPermissionsAgent(WebAutomationSession&, Inspector::BackendDispatcher&);
    ~BidiPermissionsAgent() override;

    // Returns the state set by permissions.setPermission for a page in the given user context whose top-level
    // origin is topOrigin, or std::nullopt if the remote end has not set one.
    std::optional<WebCore::PermissionState> permissionStateOverride(const String& userContextID, WebCore::PermissionName, const WebCore::SecurityOriginData& topOrigin) const;

    // Inspector::BidiPermissionsBackendDispatcherHandler methods.
    void setPermission(Ref<JSON::Object>&& descriptor, const String& origin, Inspector::Protocol::BidiPermissions::PermissionState, const String& opt_embeddedOrigin, const String& opt_userContext, Inspector::CommandCallback<void>&&) override;

private:
    void setStorageAccessPermission(const String& userContextID, const String& origin, const String& embeddedOrigin, bool granted, Inspector::CommandCallback<void>&&);

    // The permission store entries set through WebDriver BiDi, for the permissions whose state WebKit
    // answers in the UI process. Keyed by user context ID and then by the permission key, which is the
    // top-level origin for these permissions.
    // https://www.w3.org/TR/permissions/#dfn-permission-store
    struct PermissionStoreEntries {
        std::optional<WebCore::PermissionState> camera;
        std::optional<WebCore::PermissionState> geolocation;
        std::optional<WebCore::PermissionState> microphone;

        static bool canHoldPermission(WebCore::PermissionName);
        std::optional<WebCore::PermissionState> stateForPermission(WebCore::PermissionName) const;
        std::optional<WebCore::PermissionState>* entryForPermission(WebCore::PermissionName);
    };
    using PermissionStore = HashMap<WebCore::SecurityOriginData, PermissionStoreEntries>;

    WeakPtr<WebAutomationSession> m_session;
    const Ref<Inspector::BidiPermissionsBackendDispatcher> m_permissionsDomainDispatcher;
    HashMap<String, PermissionStore> m_permissionStores;
};

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
