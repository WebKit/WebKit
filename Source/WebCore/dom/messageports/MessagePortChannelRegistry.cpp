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
#include "MessagePortChannelRegistry.h"

#include "Logging.h"
#include <wtf/CompletionHandler.h>
#include <wtf/MainThread.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MessagePortChannelRegistry);

MessagePortChannelRegistry::MessagePortChannelRegistry() = default;

MessagePortChannelRegistry::~MessagePortChannelRegistry()
{
    ASSERT(m_openChannels.isEmpty());
}

void MessagePortChannelRegistry::didCreateMessagePortChannel(const MessagePortIdentifier& port1, const MessagePortIdentifier& port2)
{
    LOG_WITH_STREAM(MessagePorts, stream << "Registry: Creating MessagePortChannel "_s << this << " linking "_s << port1.logString() << " and "_s << port2.logString());
    RELEASE_ASSERT(isMainThread());

    MessagePortChannel::create(*this, port1, port2);
}

void MessagePortChannelRegistry::messagePortChannelCreated(MessagePortChannel& channel)
{
    RELEASE_ASSERT(isMainThread());

    bool isNewEntry1 = m_openChannels.add(channel.port1(), channel).isNewEntry;
    ASSERT_UNUSED(isNewEntry1, isNewEntry1);

    bool isNewEntry2 = m_openChannels.add(channel.port2(), channel).isNewEntry;
    ASSERT_UNUSED(isNewEntry2, isNewEntry2);
}

void MessagePortChannelRegistry::messagePortChannelDestroyed(MessagePortChannel& channel)
{
    RELEASE_ASSERT(isMainThread());

    ASSERT(m_openChannels.get(channel.port1()) == &channel);
    ASSERT(m_openChannels.get(channel.port2()) == &channel);

    m_openChannels.remove(channel.port1());
    m_openChannels.remove(channel.port2());

    m_pendingTransferOrigins.remove(channel.port1());
    m_pendingTransferOrigins.remove(channel.port2());
    m_pendingTransferDestinations.remove(channel.port1());
    m_pendingTransferDestinations.remove(channel.port2());

    LOG_WITH_STREAM(MessagePorts, stream << "Registry: After removing channel "_s << channel.logString() << " there are "_s << m_openChannels.size() << " channels left in the registry:"_s);
}

void MessagePortChannelRegistry::didEntangleLocalToRemote(const MessagePortIdentifier& local, const MessagePortIdentifier& remote, ProcessIdentifier process)
{
    RELEASE_ASSERT(isMainThread());

    // The channel might be gone if the remote side was closed.
    RefPtr channel = m_openChannels.get(local);
    if (!channel)
        return;

    ASSERT_UNUSED(remote, channel->includesPort(remote));

    channel->entanglePortWithProcess(local, process);

    // The transfer is complete, so neither end of it may claim the port anymore.
    m_pendingTransferOrigins.remove(local);
    m_pendingTransferDestinations.remove(local);
}

void MessagePortChannelRegistry::didDisentangleMessagePort(const MessagePortIdentifier& port)
{
    RELEASE_ASSERT(isMainThread());

    // The channel might be gone if the remote side was closed.
    if (RefPtr channel = m_openChannels.get(port))
        channel->disentanglePort(port);
}

void MessagePortChannelRegistry::didCloseMessagePort(const MessagePortIdentifier& port, MessagePortStatus status)
{
    RELEASE_ASSERT(isMainThread());

    LOG_WITH_STREAM(MessagePorts, stream << "Registry: MessagePort "_s << port.logString() << " closed in registry"_s);

    RefPtr channel = m_openChannels.get(port);
    if (!channel)
        return;

#ifndef NDEBUG
    if (channel && channel->hasAnyMessagesPendingOrInFlight())
        LOG_WITH_STREAM(MessagePorts, stream << "Registry: (Note) The channel closed for port "_s << port.logString() << " had messages pending or in flight"_s);
#endif

    closeTransferredPorts(channel->closePort(port, status));

    // FIXME: When making message ports be multi-process, this should probably push a notification
    // to the remaining port to tell it this port closed.
}

bool MessagePortChannelRegistry::didPostMessageToRemote(MessageWithMessagePorts&& message, const MessagePortIdentifier& remoteTarget, CompletionHandlerCallingScope&& blobURLsInFlight)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

    LOG_WITH_STREAM(MessagePorts, stream << "Registry: Posting message to MessagePort "_s << remoteTarget.logString() << " in registry"_s);

    // The channel might be gone if the remote side was closed.
    RefPtr channel = m_openChannels.get(remoteTarget);
    if (!channel) {
        LOG_WITH_STREAM(MessagePorts, stream << "Registry: Could not find MessagePortChannel for port "_s << remoteTarget.logString() << "; It was probably closed. Message will be dropped."_s);
        closeTransferredPorts(WTF::move(message.transferredPorts));
        return false;
    }

    if (!channel->isPortOpen(remoteTarget)) {
        LOG_WITH_STREAM(MessagePorts, stream << "Registry: MessagePort "_s << remoteTarget.logString() << " is not open. Message will be dropped."_s);
        closeTransferredPorts(WTF::move(message.transferredPorts));
        return false;
    }

    return channel->postMessageToRemote(WTF::move(message), remoteTarget, WTF::move(blobURLsInFlight));
}

void MessagePortChannelRegistry::didDropMessageFromProcess(Vector<TransferredMessagePort>&& transferredPorts, ProcessIdentifier origin)
{
    RELEASE_ASSERT(isMainThread());

    // Only close the ports this process disentangled for transfer; it has no say over any others.
    transferredPorts.removeAllMatching([&](auto& transferredPort) {
        return !claimPendingTransferOrigin(transferredPort.first, origin);
    });
    closeTransferredPorts(WTF::move(transferredPorts));
}

void MessagePortChannelRegistry::closeTransferredPorts(Vector<TransferredMessagePort>&& worklist)
{
    // These ports were disentangled for transfer but will never be entangled, so nothing else would close them.
    // Closing one can drop messages carrying more ports, so use a worklist rather than recursing.
    while (!worklist.isEmpty()) {
        auto port = worklist.takeLast().first;
        RefPtr channel = m_openChannels.get(port);
        if (!channel)
            continue;

        // A port that a process owns, or that is on its way to one, is not ours to close.
        if (channel->processForPort(port) || m_pendingTransferDestinations.contains(port))
            continue;

        worklist.appendVector(channel->closePort(port, MessagePortStatus::Closed));
    }
}

void MessagePortChannelRegistry::takeAllMessagesForPort(const MessagePortIdentifier& port, CompletionHandler<void(Vector<MessageWithMessagePorts>&&, CompletionHandler<void()>&&)>&& callback)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

    LOG_WITH_STREAM(MessagePorts, stream << "Registry: Taking all messages for MessagePort "_s << port.logString());

    // The channel might be gone if the remote side was closed.
    RefPtr channel = m_openChannels.get(port);
    if (!channel) {
        callback({ }, [] { });
        return;
    }

    channel->takeAllMessagesForPort(port, WTF::move(callback));
}

MessagePortChannel* MessagePortChannelRegistry::existingChannelContainingPort(const MessagePortIdentifier& port)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

    return m_openChannels.get(port);
}

void MessagePortChannelRegistry::recordPendingTransferOrigin(const MessagePortIdentifier& port, ProcessIdentifier origin)
{
    RELEASE_ASSERT(isMainThread());
    m_pendingTransferOrigins.set(port, origin);
}

bool MessagePortChannelRegistry::claimPendingTransferOrigin(const MessagePortIdentifier& port, ProcessIdentifier expected)
{
    RELEASE_ASSERT(isMainThread());
    auto it = m_pendingTransferOrigins.find(port);
    if (it == m_pendingTransferOrigins.end() || it->value != expected)
        return false;
    m_pendingTransferOrigins.remove(it);
    return true;
}

void MessagePortChannelRegistry::recordPendingTransferDestination(const MessagePortIdentifier& port, ProcessIdentifier destination)
{
    RELEASE_ASSERT(isMainThread());
    m_pendingTransferDestinations.set(port, destination);
}

bool MessagePortChannelRegistry::claimPendingTransferDestination(const MessagePortIdentifier& port, ProcessIdentifier expected)
{
    RELEASE_ASSERT(isMainThread());
    auto it = m_pendingTransferDestinations.find(port);
    if (it == m_pendingTransferDestinations.end() || it->value != expected)
        return false;
    m_pendingTransferDestinations.remove(it);
    return true;
}

} // namespace WebCore
