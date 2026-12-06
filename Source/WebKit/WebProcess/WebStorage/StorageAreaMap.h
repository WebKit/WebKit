/*
 * Copyright (C) 2013-2020 Apple Inc. All rights reserved.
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

#include "MessageReceiver.h"
#include "StorageAreaIdentifier.h"
#include "StorageAreaImplIdentifier.h"
#include "StorageAreaMapIdentifier.h"
#include <WebCore/SecurityOrigin.h>
#include <WebCore/StorageArea.h>
#include <wtf/Forward.h>
#include <wtf/HashCountedSet.h>
#include <wtf/Identified.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebCore {
class SecurityOrigin;
class StorageMap;
struct ClientOrigin;
}

namespace WebKit {

class StorageAreaImpl;
class StorageNamespaceImpl;

class StorageAreaMap final : public RefCounted<StorageAreaMap>, public IPC::MessageReceiver, public Identified<StorageAreaMapIdentifier> {
    WTF_MAKE_TZONE_ALLOCATED(StorageAreaMap);
public:
    static Ref<StorageAreaMap> create(StorageNamespaceImpl& storageNamespace, Ref<const WebCore::SecurityOrigin>&& securityOrigin)
    {
        return adoptRef(*new StorageAreaMap(storageNamespace, WTF::move(securityOrigin)));
    }

    ~StorageAreaMap();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    WebCore::StorageType type() const { return m_type; }

    unsigned length();
    RefPtr<StringImpl> key(unsigned index);
    RefPtr<StringImpl> item(StringImpl* key);
    void setItem(WebCore::LocalFrame& sourceFrame, StorageAreaImpl* sourceArea, StringImpl* key, StringImpl* value, bool& quotaException);
    void removeItem(WebCore::LocalFrame& sourceFrame, StorageAreaImpl* sourceArea, StringImpl* key);
    void clear(WebCore::LocalFrame& sourceFrame, StorageAreaImpl* sourceArea);
    bool contains(StringImpl* key);

    // IPC::MessageReceiver
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;

    const WebCore::SecurityOrigin& securityOrigin() const LIFETIME_BOUND { return m_securityOrigin.get(); }

    void connect();
    void disconnect();
    NODELETE void incrementUseCount();
    void decrementUseCount();

private:
    StorageAreaMap(StorageNamespaceImpl&, Ref<const WebCore::SecurityOrigin>&&);

    void didSetItem(uint64_t mapSeed, StringImpl* key, bool hasError, HashMap<RefPtr<StringImpl>, RefPtr<StringImpl>>&&);
    void didRemoveItem(uint64_t mapSeed, StringImpl* key, bool hasError, HashMap<RefPtr<StringImpl>, RefPtr<StringImpl>>&&);
    NODELETE void didClear(uint64_t mapSeed);

    // Message handlers.
    void dispatchStorageEvent(const std::optional<StorageAreaImplIdentifier>& sourceStorageAreaID, StringImpl* key, StringImpl* oldValue, StringImpl* newValue, StringImpl* urlString, uint64_t messageIdentifier);
    void clearCache(uint64_t messageIdentifier);

    void syncOneItem(StringImpl* key, StringImpl* value);
    void syncItems(HashMap<RefPtr<StringImpl>, RefPtr<StringImpl>>&&);
    WebCore::StorageMap& ensureMap() LIFETIME_BOUND;
    WebCore::StorageType computeStorageType() const;
    WebCore::ClientOrigin clientOrigin() const;

    void applyChange(StringImpl* key, StringImpl* newValue);
    void dispatchSessionStorageEvent(const std::optional<StorageAreaImplIdentifier>&, StringImpl* key, StringImpl* oldValue, StringImpl* newValue, StringImpl* urlString);
    void dispatchLocalStorageEvent(const std::optional<StorageAreaImplIdentifier>&, StringImpl* key, StringImpl* oldValue, StringImpl* newValue, StringImpl* urlString);

    enum class SendMode : bool { Async, Sync };
    void sendConnectMessage(SendMode);
    void connectSync();
    void didConnect(std::optional<StorageAreaIdentifier>, HashMap<RefPtr<StringImpl>, RefPtr<StringImpl>>&&, uint64_t messageIdentifier);

    uint64_t m_lastHandledMessageIdentifier { 0 };
    WeakRef<StorageNamespaceImpl> m_namespace;
    const Ref<const WebCore::SecurityOrigin> m_securityOrigin;
    std::unique_ptr<WebCore::StorageMap> m_map;
    std::optional<StorageAreaIdentifier> m_remoteAreaIdentifier;
    HashCountedSet<RefPtr<StringImpl>> m_pendingValueChanges;
    uint64_t m_currentSeed { 1 };
    unsigned m_quotaInBytes;
    WebCore::StorageType m_type;
    uint64_t m_useCount { 0 };
    bool m_hasPendingClear { false };
    bool m_isWaitingForConnectReply { false };
};

} // namespace WebKit
