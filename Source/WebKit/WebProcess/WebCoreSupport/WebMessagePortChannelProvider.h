/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/ArrayBuffer.h>
#include <WebCore/MessagePortChannelProvider.h>
#include <WebCore/MessagePortIdentifier.h>
#include <WebCore/MessageWithMessagePorts.h>
#include <WebCore/NonSerializedDataToken.h>
#include <WebCore/SerializedScriptValue.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/Lock.h>
#include <wtf/TZoneMalloc.h>

namespace WebKit {

class WebMessagePortChannelProvider final : public WebCore::MessagePortChannelProvider {
    WTF_MAKE_TZONE_ALLOCATED(WebMessagePortChannelProvider);
public:
    NODELETE static WebMessagePortChannelProvider& singleton();

    void messagePortSentToRemote(const WebCore::MessagePortIdentifier&);
    void noteMessagesAvailableFromNetwork(const WebCore::MessagePortIdentifier&);
    void dropNonSerializableInProcessCache(WebCore::NonSerializedDataIdentifier);
    void networkProcessConnectionClosed();

    // Don't do anything in ref() / deref() since this class is a singleton.
    void ref() const { }
    void deref() const { }

    void ensureMessagePortCreatedWithRoundtrip(CompletionHandler<void()>&&);

private:
    WebMessagePortChannelProvider();
    ~WebMessagePortChannelProvider() final;

    void createNewMessagePortChannel(const WebCore::MessagePortIdentifier& local, const WebCore::MessagePortIdentifier& remote) final;
    void entangleLocalPortInThisProcessToRemote(const WebCore::MessagePortIdentifier& local, const WebCore::MessagePortIdentifier& remote) final;
    void messagePortDisentangled(const WebCore::MessagePortIdentifier& local) final;
    void messagePortClosed(const WebCore::MessagePortIdentifier& local) final;
    void takeAllMessagesForPort(const WebCore::MessagePortIdentifier&, CompletionHandler<void(Vector<WebCore::MessageWithMessagePorts>&&, CompletionHandler<void()>&&)>&&) final;
    void takeAllMessagesFromNetworkProcess(const WebCore::MessagePortIdentifier&, CompletionHandler<void(Vector<WebCore::MessageWithMessagePorts>&&, CompletionHandler<void()>&&)>&&);
    void postMessageToRemote(WebCore::MessageWithMessagePorts&&, const WebCore::MessagePortIdentifier& remoteTarget) final;

    Lock m_inProcessLock;
    HashMap<WebCore::MessagePortIdentifier, Vector<WebCore::MessageWithMessagePorts>> m_inProcessPortMessages;
    HashMap<WebCore::MessagePortIdentifier, WebCore::MessagePortIdentifier> m_inProcessRemote;
    HashSet<WebCore::MessagePortIdentifier> m_needsNetworkSync;
    HashSet<WebCore::MessagePortIdentifier> m_networkTakeInFlight;

    using NonSerializedDataToken = WebCore::SerializedScriptValue::NonSerializedDataToken;
    // FIXME: this data registry currently only holds SharedArrayBuffer contents
    // but it should be generalized for other non-serializable types.
    HashMap<WebCore::NonSerializedDataIdentifier, std::unique_ptr<Vector<JSC::ArrayBufferContents>>> m_nonSerializedDataRegistry;
    HashSet<WebCore::MessagePortIdentifier> m_portsKnownToNetworkProcess;
};

} // namespace WebKit
