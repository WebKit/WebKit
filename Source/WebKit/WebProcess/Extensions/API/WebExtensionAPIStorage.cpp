/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Igalia, S.L. All rights reserved.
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
#include "WebExtensionAPIStorage.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include "WebExtensionAPINamespace.h"
#include "WebExtensionAPIStorageArea.h"
#include "WebExtensionContextMessages.h"
#include "WebExtensionContextProxy.h"
#include "WebExtensionDataType.h"
#include "WebExtensionUtilities.h"
#include <wtf/Borrow.h>

namespace WebKit {

bool WebExtensionAPIStorage::isPropertyAllowed(const ASCIILiteral& propertyName, WebPage*)
{
    if (protect(extensionContext())->isUnsupportedAPI(propertyPath(), propertyName)) [[unlikely]]
        return false;

    if (isForTrustedContext())
        return true;

    return extensionContext().isStorageAllowedInUntrustedContexts(toWebExtensionDataType(StringImpl::create(propertyName).ptr()));
}

WebExtensionAPIStorageArea& WebExtensionAPIStorage::local() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/storage/local

    if (!m_local)
        lazyInitialize(m_local, WebExtensionAPIStorageArea::create(*this, WebExtensionDataType::Local));

    return *m_local;
}

WebExtensionAPIStorageArea& WebExtensionAPIStorage::session() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/storage/session

    if (!m_session)
        lazyInitialize(m_session, WebExtensionAPIStorageArea::create(*this, WebExtensionDataType::Session));

    return *m_session;
}

WebExtensionAPIStorageArea& WebExtensionAPIStorage::sync() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/storage/sync

    if (!m_sync)
        lazyInitialize(m_sync, WebExtensionAPIStorageArea::create(*this, WebExtensionDataType::Sync));

    return *m_sync;
}

WebExtensionAPIStorageArea& WebExtensionAPIStorage::storageAreaForType(WebExtensionDataType storageType) LIFETIME_BOUND
{
    switch (storageType) {
    case WebExtensionDataType::Local:
        return local();
    case WebExtensionDataType::Session:
        return session();
    case WebExtensionDataType::Sync:
        return sync();
    }

    ASSERT_NOT_REACHED();
    return local();
}

WebExtensionAPIEvent& WebExtensionAPIStorage::onChanged() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/storage/onChanged

    if (!m_onChanged)
        lazyInitialize(m_onChanged, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::StorageOnChanged));

    return *m_onChanged;
}

void WebExtensionContextProxy::dispatchStorageChangedEvent(const Vector<RefPtr<StringImpl>>& changesJSON, WebExtensionDataType dataType, WebExtensionContentWorldType contentWorldType)
{
    if (!hasDOMWrapperWorld(contentWorldType))
        return;

    RefPtr changes = JSON::Object::create();

    for (auto& json : borrow(changesJSON)) {
        RefPtr value = JSON::Value::parseJSON(json);
        if (!value)
            continue;

        RefPtr object = value->asObject();
        if (!object)
            continue;

        changes = mergeJSON(changes, object);
    }

    auto areaName = toAPIString(dataType);

    auto changesArgument = changes->toJSONString();
    enumerateFramesAndNamespaceObjects([&](WebFrame&, auto& namespaceObject) {
        protect(protect(namespaceObject.storage())->onChanged())->invokeListenersWithJSArgument({ changesArgument, true }, { areaName, false });
        protect(protect(protect(namespaceObject.storage())->storageAreaForType(dataType))->onChanged())->invokeListenersWithJSArgument({ changesArgument, true }, { areaName, false });
    }, toDOMWrapperWorld(contentWorldType));
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
