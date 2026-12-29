/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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
#include "StreamClientConnection.h"
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(COCOA)
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace IPC {

WTF_MAKE_TZONE_ALLOCATED_IMPL(StreamClientConnection);
WTF_MAKE_TZONE_ALLOCATED_IMPL(StreamClientConnection::DedicatedConnectionClient);

// FIXME(http://webkit.org/b/238986): Workaround for not being able to deliver messages from the dedicated connection to the work queue the client uses.

StreamClientConnection::DedicatedConnectionClient::DedicatedConnectionClient(StreamClientConnection& owner, Connection::Client& receiver)
    : m_owner(owner)
    , m_receiver(receiver)
{
}

void StreamClientConnection::DedicatedConnectionClient::didReceiveMessage(Connection& connection, Decoder& decoder)
{
    if (RefPtr receiver = m_receiver.get())
        receiver->didReceiveMessage(connection, decoder);
}

void StreamClientConnection::DedicatedConnectionClient::didReceiveSyncMessage(Connection& connection, Decoder& decoder, UniqueRef<Encoder>& replyEncoder)
{
    if (RefPtr receiver = m_receiver.get())
        receiver->didReceiveSyncMessage(connection, decoder, replyEncoder);
}

void StreamClientConnection::DedicatedConnectionClient::didClose(Connection& connection)
{
    // Client is expected to listen to Connection::didClose() from the connection it sent to the dedicated connection to.
    if (RefPtr receiver = m_receiver.get())
        receiver->didClose(connection);
}

void StreamClientConnection::DedicatedConnectionClient::didReceiveInvalidMessage(Connection&, MessageName, const Vector<uint32_t>&)
{
    ASSERT_NOT_REACHED(); // The sender is expected to be trusted, so all invalid messages are programming errors.
}

std::optional<StreamClientConnection::StreamConnectionPair> StreamClientConnection::create(unsigned bufferSizeLog2, Seconds defaultTimeoutDuration)
{
    auto connectionIdentifiers = Connection::createConnectionIdentifierPair();
    if (!connectionIdentifiers)
        return std::nullopt;
    auto clientWait = createEventSignalPair();
    if (!clientWait)
        return std::nullopt;
    auto buffer = StreamClientConnectionBuffer::create(bufferSizeLog2, WTF::move(clientWait->event));
    if (!buffer)
        return std::nullopt;
    // Create StreamClientConnection with "server" type Connection. The caller will send the "client" type connection identifier via
    // IPC to the other side, where StreamServerConnection will be created with "client" type Connection.
    // For Connection, "server" means the connection which was created first, the connection which is not sent through IPC to other party.
    // For Connection, "client" means the connection which was established by receiving it through IPC and creating IPC::Connection out from the identifier.
    // The "Client" in StreamClientConnection means the party that mostly does sending, e.g. untrusted party.
    // The "Server" in StreamServerConnection means the party that mostly does receiving, e.g. the trusted party which holds the destination object to communicate with.
    auto dedicatedConnection = Connection::createServerConnection(WTF::move(connectionIdentifiers->server));
    auto clientConnection = adoptRef(*new StreamClientConnection(WTF::move(dedicatedConnection), WTF::move(*buffer), defaultTimeoutDuration));
    StreamServerConnection::Handle serverHandle {
        WTF::move(connectionIdentifiers->client),
        clientConnection->m_buffer.createHandle(),
        WTF::move(clientWait->signal)
    };
    return StreamClientConnection::StreamConnectionPair { WTF::move(clientConnection), WTF::move(serverHandle) };
}

StreamClientConnection::StreamClientConnection(Ref<Connection> connection, StreamClientConnectionBuffer&& buffer, Seconds defaultTimeoutDuration)
    : m_connection(WTF::move(connection))
    , m_buffer(WTF::move(buffer))
    , m_defaultTimeoutDuration(defaultTimeoutDuration)
{
}

StreamClientConnection::~StreamClientConnection()
{
    ASSERT(!m_connection->isValid());
}

void StreamClientConnection::enqueueMessage(Connection& connection, UniqueRef<Decoder>&& messageIn)
{
    auto message = WTF::move(messageIn);
    if (message->messageName() != MessageName::InitializeStreamClientConnection || m_buffer.hasWakeUpSemaphore()) {
        // Currently sender is trusted, this is just a implementation error.
        // In the future, these error modes are eliminated by client allocating the wake up signal, too.
        ASSERT_NOT_REACHED();
        return;
    }
    auto wakeUp = message->decode<Semaphore>();
    if (!wakeUp) {
        ASSERT_NOT_REACHED();
        return;
    }
    m_buffer.setWakeUpSemaphore(WTF::move(*wakeUp));
}

void StreamClientConnection::setMaxBatchSize(unsigned size)
{
    m_maxBatchSize = size;
    m_buffer.wakeUpServer();
}

void StreamClientConnection::open(Connection::Client& receiver, SerialFunctionDispatcher& dispatcher)
{
    lazyInitialize(m_dedicatedConnectionClient, makeUniqueWithoutRefCountedCheck<DedicatedConnectionClient>(*this, receiver));
    m_hasMessageReceiveQueue = true;
    m_connection->addMessageReceiveQueue(*this, { ReceiverName::IPC, 0 });
    m_connection->open(protect(*m_dedicatedConnectionClient), dispatcher);
}

Error StreamClientConnection::flushSentMessages()
{
    auto timeout = defaultTimeout();
    wakeUpServer(WakeUpServer::Yes);
    return m_connection->flushSentMessages(WTF::move(timeout));
}

Error StreamClientConnection::waitForAnyAsyncReplyAndDispatchImmediately()
{
    return waitForAnyAsyncReplyAndDispatchImmediately(defaultTimeout());
}

Error StreamClientConnection::waitForAnyAsyncReplyAndDispatchImmediately(Timeout timeout)
{
    // The replies of the stream messages arrive on the connection, like the replies of the out-of-stream messages.
    return m_connection->waitForAnyAsyncReplyAndDispatchImmediately(timeout);
}

void StreamClientConnection::close()
{
    m_connection->close();
}

void StreamClientConnection::invalidate()
{
    m_connection->invalidate();
    if (!m_hasMessageReceiveQueue)
        return;
    m_hasMessageReceiveQueue = false;
    m_connection->removeMessageReceiveQueue({ ReceiverName::IPC, 0 });
}

void StreamClientConnection::wakeUpServer(WakeUpServer wakeUpResult)
{
    if (wakeUpResult == WakeUpServer::No && !m_batchSize)
        return;
    m_buffer.wakeUpServer();
    m_batchSize = 0;
}

void StreamClientConnection::wakeUpServerBatched(WakeUpServer wakeUpResult)
{
    if (wakeUpResult == WakeUpServer::Yes || m_batchSize) {
        m_batchSize++;
        if (m_batchSize >= m_maxBatchSize)
            wakeUpServer(WakeUpServer::Yes);
    }
}

StreamClientConnectionBuffer& StreamClientConnection::bufferForTesting() LIFETIME_BOUND
{
    return m_buffer;
}

Connection& StreamClientConnection::connectionForTesting() LIFETIME_BOUND
{
    return m_connection.get();
}

void StreamClientConnection::addWorkQueueMessageReceiver(ReceiverName name, WorkQueue& workQueue, WorkQueueMessageReceiverBase& receiver, uint64_t destinationID)
{
    m_connection->addWorkQueueMessageReceiver(name, workQueue, receiver, destinationID);
}

void StreamClientConnection::removeWorkQueueMessageReceiver(ReceiverName name, uint64_t destinationID)
{
    m_connection->removeWorkQueueMessageReceiver(name, destinationID);
}

#if ENABLE(CORE_IPC_SIGNPOSTS)

std::atomic<StreamClientConnection::SignpostState> StreamClientConnection::s_signpostState { SignpostState::NotChecked };

void StreamClientConnection::forceEnableSignposts()
{
    s_signpostState.store(SignpostState::Enabled, std::memory_order_relaxed);
}

void StreamClientConnection::signpostsEnabledSlow()
{
    bool enabled = !isInAuxiliaryProcess() && CFPreferencesGetAppBooleanValue(CFSTR("WebKitDebugStreamingIPCSignposts"), kCFPreferencesCurrentApplication, nullptr);
    s_signpostState.store(enabled ? SignpostState::Enabled : SignpostState::Disabled, std::memory_order_relaxed);
}

uintptr_t StreamClientConnection::generateSignpostIdentifier()
{
    static std::atomic<uintptr_t> identifier;
    return ++identifier;
}

void StreamClientConnection::emitSendSignpost(MessageName messageName)
{
    // Signposts can turn in to log message IPCs when emitted from WebContent. Don't emit a signpost
    // for log messages to avoid an infinite number of signposts.
    if (signpostsEnabled() && receiverName(messageName) != IPC::ReceiverName::LogStream) [[unlikely]]
        WTFEmitSignpost(generateSignpostIdentifier(), StreamClientConnection, "send: %" PUBLIC_LOG_STRING, description(messageName).characters());
}

#endif

}
