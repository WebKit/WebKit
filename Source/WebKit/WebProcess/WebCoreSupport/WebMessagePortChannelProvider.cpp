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

#include "config.h"
#include "WebMessagePortChannelProvider.h"

#include "NetworkConnectionToWebProcessMessages.h"
#include "NetworkProcessConnection.h"
#include "WebProcess.h"
#include <WebCore/MessagePort.h>
#include <WebCore/MessagePortIdentifier.h>
#include <WebCore/MessageWithMessagePorts.h>
#include <WebCore/SerializedScriptValue.h>
#include <wtf/Borrow.h>
#include <wtf/MainThread.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebMessagePortChannelProvider);

WebMessagePortChannelProvider& WebMessagePortChannelProvider::singleton()
{
    static WebMessagePortChannelProvider* provider = new WebMessagePortChannelProvider;
    return *provider;
}

WebMessagePortChannelProvider::WebMessagePortChannelProvider() = default;

WebMessagePortChannelProvider::~WebMessagePortChannelProvider()
{
    ASSERT_NOT_REACHED();
}

static inline IPC::Connection& networkProcessConnection()
{
    return WebProcess::singleton().ensureNetworkProcessConnection().connection();
}

void WebMessagePortChannelProvider::createNewMessagePortChannel(const MessagePortIdentifier& port1, const MessagePortIdentifier& port2)
{
    // A channel that outlived a Networking process is created again before one of its ports is shipped.
    // It is already known if its first creation was still on its way from a worker thread when the connection closed.
    {
        Locker locker { m_inProcessLock };
        if (m_portsKnownToNetworkProcess.contains(port1) || m_portsKnownToNetworkProcess.contains(port2))
            return;

        ASSERT(!m_inProcessPortMessages.contains(port1));
        ASSERT(!m_inProcessPortMessages.contains(port2));
        m_inProcessPortMessages.add(port1, Vector<MessageWithMessagePorts> { });
        m_inProcessPortMessages.add(port2, Vector<MessageWithMessagePorts> { });
        m_inProcessRemote.add(port1, port2);
        m_inProcessRemote.add(port2, port1);
        m_portsKnownToNetworkProcess.add(port1);
        m_portsKnownToNetworkProcess.add(port2);
    }

    protect(networkProcessConnection())->send(Messages::NetworkConnectionToWebProcess::CreateNewMessagePortChannel { port1, port2 }, 0);
}

void WebMessagePortChannelProvider::entangleLocalPortInThisProcessToRemote(const MessagePortIdentifier& local, const MessagePortIdentifier& remote)
{
    {
        Locker locker { m_inProcessLock };
        m_inProcessPortMessages.add(local, Vector<MessageWithMessagePorts> { });
        m_inProcessRemote.set(local, remote);
        m_portsKnownToNetworkProcess.add(local);
    }

    protect(networkProcessConnection())->send(Messages::NetworkConnectionToWebProcess::EntangleLocalPortInThisProcessToRemote { local, remote }, 0);
}

void WebMessagePortChannelProvider::messagePortDisentangled(const MessagePortIdentifier& port)
{
    {
        Locker locker { m_inProcessLock };
        m_portsKnownToNetworkProcess.remove(port);
    }
    protect(networkProcessConnection())->send(Messages::NetworkConnectionToWebProcess::MessagePortDisentangled { port }, 0);
}

void WebMessagePortChannelProvider::messagePortSentToRemote(const WebCore::MessagePortIdentifier& port)
{
    Vector<MessageWithMessagePorts> inProcessPortMessages;
    {
        Locker locker { m_inProcessLock };
        inProcessPortMessages = m_inProcessPortMessages.take(port);
        m_inProcessRemote.remove(port);
        m_needsNetworkSync.remove(port);
        m_networkTakeInFlight.remove(port);
    }
    for (auto& message : borrow(inProcessPortMessages))
        postMessageToRemote(WTF::move(message), port);
}

void WebMessagePortChannelProvider::noteMessagesAvailableFromNetwork(const WebCore::MessagePortIdentifier& port)
{
    Locker locker { m_inProcessLock };
    m_needsNetworkSync.add(port);
}

void WebMessagePortChannelProvider::dropNonSerializableInProcessCache(WebCore::NonSerializedDataIdentifier identifier)
{
    m_nonSerializedDataRegistry.remove(identifier);
}

void WebMessagePortChannelProvider::networkProcessConnectionClosed()
{
    ASSERT(isMainRunLoop());

    {
        Locker locker { m_inProcessLock };
        m_inProcessPortMessages.clear();
        m_inProcessRemote.clear();
        m_needsNetworkSync.clear();
        m_networkTakeInFlight.clear();
        m_portsKnownToNetworkProcess.clear();
    }
    MessagePort::notifyAllConnectionsClosed();
}

void WebMessagePortChannelProvider::messagePortClosed(const MessagePortIdentifier& port)
{
    bool knownToNetworkProcess = false;
    {
        Locker locker { m_inProcessLock };
        m_inProcessPortMessages.remove(port);
        m_inProcessRemote.remove(port);
        m_needsNetworkSync.remove(port);
        m_networkTakeInFlight.remove(port);
        knownToNetworkProcess = m_portsKnownToNetworkProcess.remove(port);
    }
    if (!knownToNetworkProcess)
        return;
    protect(networkProcessConnection())->send(Messages::NetworkConnectionToWebProcess::MessagePortClosed { port }, 0);
}

void WebMessagePortChannelProvider::takeAllMessagesForPort(const MessagePortIdentifier& port, CompletionHandler<void(Vector<MessageWithMessagePorts>&&, CompletionHandler<void()>&&)>&& completionHandler)
{
    std::optional<Vector<MessageWithMessagePorts>> inProcessMessages;
    bool askNetworkProcess = false;
    {
        Locker locker { m_inProcessLock };
        auto iterator = m_inProcessPortMessages.find(port);
        bool remoteInProcess = false;
        if (iterator != m_inProcessPortMessages.end()) {
            if (auto remote = m_inProcessRemote.getOptional(port))
                remoteInProcess = m_inProcessPortMessages.contains(*remote);
        }
        bool knownToNetworkProcess = m_portsKnownToNetworkProcess.contains(port);
        bool needsNetworkSync = m_needsNetworkSync.contains(port);
        bool networkTakeInFlight = m_networkTakeInFlight.contains(port);

        if (remoteInProcess && knownToNetworkProcess && !needsNetworkSync && !networkTakeInFlight)
            inProcessMessages = std::exchange(iterator->value, { });
        else if (knownToNetworkProcess && !(remoteInProcess && networkTakeInFlight)) {
            m_needsNetworkSync.remove(port);
            if (remoteInProcess)
                m_networkTakeInFlight.add(port);
            askNetworkProcess = true;
        }
    }
    if (inProcessMessages)
        return completionHandler(WTF::move(*inProcessMessages), CompletionHandler<void()> { [] { }, CompletionHandlerCallThread::MainThread });
    if (!askNetworkProcess)
        return completionHandler({ }, CompletionHandler<void()> { [] { }, CompletionHandlerCallThread::MainThread });

    if (!isMainRunLoop()) {
        callOnMainRunLoop([port, completionHandler = WTF::move(completionHandler)] mutable {
            WebMessagePortChannelProvider::singleton().takeAllMessagesFromNetworkProcess(port, WTF::move(completionHandler));
        });
        return;
    }

    takeAllMessagesFromNetworkProcess(port, WTF::move(completionHandler));
}

void WebMessagePortChannelProvider::takeAllMessagesFromNetworkProcess(const MessagePortIdentifier& port, CompletionHandler<void(Vector<MessageWithMessagePorts>&&, CompletionHandler<void()>&&)>&& completionHandler)
{
    ASSERT(isMainRunLoop());

    // This attempt to takeAllMessagesForPort might asynchronously have come from a worker thread while
    // all ports were being detached due to disconnection from the networking process.
    // Gracefully fail in this case.
    bool knownToNetworkProcess = false;
    {
        Locker locker { m_inProcessLock };
        knownToNetworkProcess = m_portsKnownToNetworkProcess.contains(port);
        if (!knownToNetworkProcess)
            m_networkTakeInFlight.remove(port);
    }
    if (!knownToNetworkProcess)
        return completionHandler({ }, [] { });

    protect(networkProcessConnection())->sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::TakeAllMessagesForPort { port }, [completionHandler = WTF::move(completionHandler), port](Vector<WebCore::MessageWithMessagePorts>&& messages, std::optional<MessageBatchIdentifier> messageBatchIdentifier) mutable {
        auto& provider = WebMessagePortChannelProvider::singleton();
        if (!messageBatchIdentifier) {
            {
                Locker locker { provider.m_inProcessLock };
                provider.m_networkTakeInFlight.remove(port);
            }
            return completionHandler({ }, [] { }); // IPC failure.
        }

        for (auto& message : borrow(messages)) {
            if (auto& serializedScriptValue = message.message) {
                if (auto token = serializedScriptValue->nonSerializedDataToken()) {
                    if (token->processIdentifier == Process::identifier())
                        serializedScriptValue->sharedBufferContentsArray() = provider.m_nonSerializedDataRegistry.take(token->identifier);
                    else
                        protect(networkProcessConnection())->send(Messages::NetworkConnectionToWebProcess::DropNonSerializableInProcessCache { token->processIdentifier, token->identifier }, 0);
                    serializedScriptValue->setNonSerializedDataToken(std::nullopt);
                }
            }
        }

        bool syncAgain = false;
        {
            Locker locker { provider.m_inProcessLock };
            provider.m_networkTakeInFlight.remove(port);
            auto iterator = provider.m_inProcessPortMessages.find(port);
            if (iterator != provider.m_inProcessPortMessages.end()) {
                auto pendingMessages = std::exchange(iterator->value, { });
                messages.appendVector(WTF::move(pendingMessages));
            }
            syncAgain = provider.m_needsNetworkSync.contains(port);
        }
        completionHandler(WTF::move(messages), [messageBatchIdentifier, port, syncAgain] {
            protect(networkProcessConnection())->send(Messages::NetworkConnectionToWebProcess::DidDeliverMessagePortMessages { *messageBatchIdentifier }, 0);
            if (syncAgain)
                MessagePort::notifyMessageAvailable(port);
        });
    }, 0);
}

void WebMessagePortChannelProvider::postMessageToRemote(MessageWithMessagePorts&& message, const MessagePortIdentifier& remoteTarget)
{
    bool postedInProcess = false;
    {
        Locker locker { m_inProcessLock };
        auto iterator = m_inProcessPortMessages.find(remoteTarget);
        if (iterator != m_inProcessPortMessages.end()) {
            iterator->value.append(WTF::move(message));
            postedInProcess = true;
        }
    }
    if (postedInProcess) {
        MessagePort::notifyMessageAvailable(remoteTarget);
        return;
    }

    if (!isMainRunLoop()) {
        callOnMainRunLoop([message = WTF::move(message), remoteTarget] mutable {
            WebMessagePortChannelProvider::singleton().postMessageToRemote(WTF::move(message), remoteTarget);
        });
        return;
    }

    for (auto& port : borrow(message.transferredPorts))
        messagePortSentToRemote(port.first);

    Vector<URL> blobURLs;
    if (auto& serializedScriptValue = message.message) {
        blobURLs = serializedScriptValue->blobURLs().map([](auto& blobURL) {
            return URL { blobURL };
        });
        if (serializedScriptValue->sharedBufferContentsArray() && !serializedScriptValue->sharedBufferContentsArray()->isEmpty()) {
            auto identifier = WebCore::NonSerializedDataIdentifier::generate();
            m_nonSerializedDataRegistry.add(identifier, std::exchange(serializedScriptValue->sharedBufferContentsArray(), nullptr));
            serializedScriptValue->setNonSerializedDataToken(NonSerializedDataToken { Process::identifier(), identifier });
        }
    }

    if (RefPtr serializedScriptValue = message.message)
        serializedScriptValue->sinkBuffersIntoTransferHandles();

    protect(networkProcessConnection())->send(Messages::NetworkConnectionToWebProcess::PostMessageToRemote { message, remoteTarget, blobURLs }, 0);
}

void WebMessagePortChannelProvider::ensureMessagePortCreatedWithRoundtrip(CompletionHandler<void()>&& callback)
{
    protect(networkProcessConnection())->sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::FlushNetworkProcessIPC(), WTF::move(callback));
}

} // namespace WebKit
