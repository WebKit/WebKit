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

#include "config.h"
#include "BidiPermissionsAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "AutomationProtocolObjects.h"
#include "BidiBrowserAgent.h"
#include "Logging.h"
#include "PageLoadState.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProcessor.h"
#include "WebDriverBidiProtocolObjects.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include "WebsiteDataStore.h"
#include <WebCore/Permissions.h>
#include <WebCore/RegistrableDomain.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/URL.h>

namespace WebKit {

using namespace Inspector;
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiPermissionsAgent);

BidiPermissionsAgent::BidiPermissionsAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_permissionsDomainDispatcher(BidiPermissionsBackendDispatcher::create(backendDispatcher, this))
{
}

BidiPermissionsAgent::~BidiPermissionsAgent() = default;

// Returns std::nullopt for a string that is not the serialization of a tuple origin, such as "" or "UNKNOWN".
static std::optional<SecurityOriginData> tupleOriginFromString(const String& origin)
{
    URL url { origin };
    if (!url.isValid())
        return std::nullopt;

    auto originData = SecurityOriginData::fromURL(url);
    if (originData.isOpaque() || RegistrableDomain { originData }.isEmpty())
        return std::nullopt;

    return originData;
}

static PermissionState toPermissionState(Inspector::Protocol::BidiPermissions::PermissionState state)
{
    switch (state) {
    case Inspector::Protocol::BidiPermissions::PermissionState::Granted:
        return PermissionState::Granted;
    case Inspector::Protocol::BidiPermissions::PermissionState::Denied:
        return PermissionState::Denied;
    case Inspector::Protocol::BidiPermissions::PermissionState::Prompt:
        return PermissionState::Prompt;
    }

    ASSERT_NOT_REACHED();
    return PermissionState::Prompt;
}

bool BidiPermissionsAgent::PermissionStoreEntries::canHoldPermission(PermissionName name)
{
    return name == PermissionName::Camera || name == PermissionName::Geolocation || name == PermissionName::Microphone;
}

std::optional<PermissionState> BidiPermissionsAgent::PermissionStoreEntries::stateForPermission(PermissionName name) const
{
    switch (name) {
    case PermissionName::Camera:
        return camera;
    case PermissionName::Geolocation:
        return geolocation;
    case PermissionName::Microphone:
        return microphone;
    default:
        return std::nullopt;
    }
}

std::optional<PermissionState>* BidiPermissionsAgent::PermissionStoreEntries::entryForPermission(PermissionName name)
{
    switch (name) {
    case PermissionName::Camera:
        return &camera;
    case PermissionName::Geolocation:
        return &geolocation;
    case PermissionName::Microphone:
        return &microphone;
    default:
        return nullptr;
    }
}

std::optional<PermissionState> BidiPermissionsAgent::permissionStateOverride(const String& userContextID, PermissionName name, const SecurityOriginData& topOrigin) const
{
    auto storeIterator = m_permissionStores.find(userContextID);
    if (storeIterator == m_permissionStores.end())
        return std::nullopt;

    auto entriesIterator = storeIterator->value.find(topOrigin);
    if (entriesIterator == storeIterator->value.end())
        return std::nullopt;

    return entriesIterator->value.stateForPermission(name);
}

// https://www.w3.org/TR/permissions/#webdriver-bidi-command-permissions-setPermission
void BidiPermissionsAgent::setPermission(Ref<JSON::Object>&& descriptor, const String& origin, Inspector::Protocol::BidiPermissions::PermissionState state, const String& optionalEmbeddedOrigin, const String& optionalUserContext, CommandCallback<void>&& callback)
{
    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    auto permissionName = descriptor->getString("name"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!permissionName, InvalidParameter, "The parameter 'descriptor' must have a string 'name' property."_s);

    String userContextID = optionalUserContext.isNull() ? String { "default"_s } : optionalUserContext;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session->isValidUserContext(userContextID), NoSuchUserContext);

    auto name = Permissions::toPermissionName(permissionName);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!name, InvalidParameter, makeString("Unknown permission '"_s, permissionName, "'."_s));

    bool isStorageAccess = *name == PermissionName::StorageAccess;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!isStorageAccess && !PermissionStoreEntries::canHoldPermission(*name), NotImplemented, makeString("Permission '"_s, permissionName, "' not supported yet."_s));

    // An origin that does not parse matches no environment settings object, so setting it has no effect.
    auto topOrigin = tupleOriginFromString(origin);
    if (!topOrigin) {
        callback({ });
        return;
    }

    if (isStorageAccess) {
        // The descriptor's subFrameURL is what the endpoint took before embeddedOrigin was added to the spec.
        String embeddedOrigin = optionalEmbeddedOrigin;
        if (embeddedOrigin.isNull())
            embeddedOrigin = descriptor->getString("subFrameURL"_s);
        if (embeddedOrigin.isNull() || embeddedOrigin == "*"_s)
            embeddedOrigin = origin;

        if (!tupleOriginFromString(embeddedOrigin)) {
            callback({ });
            return;
        }

        setStorageAccessPermission(userContextID, origin, embeddedOrigin, state == Inspector::Protocol::BidiPermissions::PermissionState::Granted, WTF::move(callback));
        return;
    }

    // The permission key for these permissions is the top-level origin, so embeddedOrigin is not used.
    // https://www.w3.org/TR/permissions/#dfn-default-permission-key-generation-algorithm
    auto& entries = m_permissionStores.ensure(userContextID, [] {
        return PermissionStore { };
    }).iterator->value.ensure(*topOrigin, [] {
        return PermissionStoreEntries { };
    }).iterator->value;
    *entries.entryForPermission(*name) = toPermissionState(state);

    // Let documents with this top-level origin that observe the permission re-query its state.
    WebProcessProxy::permissionChanged(*name, *topOrigin);

    callback({ });
}

void BidiPermissionsAgent::setStorageAccessPermission(const String& userContextID, const String& origin, const String& embeddedOrigin, bool granted, CommandCallback<void>&& callback)
{
    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // The caller checked that both origins parse, so neither registrable domain is empty and a page with an
    // opaque origin, such as about:blank, cannot match.
    auto topFrameDomain = RegistrableDomain { URL { origin } };
    ASSERT(!topFrameDomain.isEmpty());

    Ref callbackAggregator = CallbackAggregator::create([callback = WTF::move(callback)] {
        callback({ });
    });

    for (Ref page : session->pagesControlledByAutomation()) {
        if (session->bidiProcessor().browserAgent().userContextForPage(page) != userContextID)
            continue;

        auto pageDomain = RegistrableDomain { page->pageLoadState().origin() };
        if (pageDomain != topFrameDomain)
            continue;

        Ref store = page->websiteDataStore();
        if (!granted)
            store->clearResourceLoadStatisticsInWebProcesses([callbackAggregator] { });
        // WebsiteDataStore::setStorageAccessPermissionForTesting() takes URLs and makes the registrable domains itself.
        store->setStorageAccessPermissionForTesting(granted, page->identifier(), origin, embeddedOrigin, [callbackAggregator] { });
    }
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
