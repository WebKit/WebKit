/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include "MessageSenderInlines.h"
#include "PushMessageForTesting.h"
#include <WebCore/PushPermissionState.h>
#include <memory>
#include <wtf/CompletionHandler.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/darwin/XPCExtras.h>
#include <wtf/darwin/XPCObjectPtr.h>

using WebKit::WebPushD::PushMessageForTesting;

namespace WebPushTool {

enum class PreferTestService : bool {
    No,
    Yes,
};

enum class WaitForServiceToExist : bool {
    No,
    Yes,
};

class Connection final : public RefCountedAndCanMakeWeakPtr<Connection>, public IPC::MessageSender {
    WTF_MAKE_TZONE_ALLOCATED(Connection);
public:
    static Ref<Connection> create(PreferTestService, RefPtr<StringImpl>&& bundleIdentifier, RefPtr<StringImpl>&& pushPartition);
    Connection(PreferTestService, RefPtr<StringImpl>&& bundleIdentifier, RefPtr<StringImpl>&& pushPartition);
    ~Connection() final { }

    void connectToService(WaitForServiceToExist);

    const RefPtr<StringImpl>& bundleIdentifier() const LIFETIME_BOUND { return m_bundleIdentifier; }
    const RefPtr<StringImpl>& pushPartition() const LIFETIME_BOUND { return m_pushPartition; }

    void sendPushMessage(PushMessageForTesting&&, CompletionHandler<void(RefPtr<StringImpl>&&)>&&);
    void getPushPermissionState(StringImpl* scope, CompletionHandler<void(WebCore::PushPermissionState)>&&);
    void requestPushPermission(StringImpl* scope, CompletionHandler<void(bool)>&&);

private:
    void sendAuditToken();

    bool performSendWithoutUsingIPCConnection(UniqueRef<IPC::Encoder>&&) const final;
    bool performSendWithAsyncReplyWithoutUsingIPCConnection(UniqueRef<IPC::Encoder>&&, CompletionHandler<void(IPC::Decoder*)>&&) const final;
    IPC::Connection* messageSenderConnection() const final { return nullptr; }
    uint64_t messageSenderDestinationID() const final { return 0; }

    RefPtr<StringImpl> m_bundleIdentifier;
    RefPtr<StringImpl> m_pushPartition;

    OSObjectPtr<xpc_connection_t> m_connection;
    ASCIILiteral m_serviceName;
};

} // namespace WebPushTool
