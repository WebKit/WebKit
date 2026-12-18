/*
 * Copyright (C) 2026 Igalia S.L. All rights reserved.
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
#include "MessagePortDirectDelivery.h"

#include "MessagePortChannelProvider.h"
#include <wtf/Borrow.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>

namespace WebCore {

MessagePortDirectDelivery& MessagePortDirectDelivery::singleton()
{
    static NeverDestroyed<MessagePortDirectDelivery> delivery;
    return delivery;
}

void MessagePortDirectDelivery::addPort(const MessagePortIdentifier& port)
{
    Locker locker { m_lock };
    auto result = m_ports.add(port, Port { });
    ASSERT_UNUSED(result, result.isNewEntry);
}

void MessagePortDirectDelivery::removePort(const MessagePortIdentifier& identifier, const MessagePortIdentifier& remote)
{
    Locker locker { m_lock };
    auto port = m_ports.takeOptional(identifier);
    if (!port)
        return;

    // Undelivered direct messages go back to MessagePortChannelProvider, ahead of any later ones.
    auto remotePort = m_ports.find(remote);
    if (port->pairing && remotePort != m_ports.end())
        unpair(remotePort->value, remote);
    unpair(*port, identifier);
}

void MessagePortDirectDelivery::unpair(Port& port, const MessagePortIdentifier& identifier)
{
    port.pairing = 0;
    port.isReady = false;
    if (port.messages.isEmpty())
        return;
    callOnMainThread([messages = std::exchange(port.messages, { }), identifier] mutable {
        for (auto& message : borrow(messages))
            MessagePortChannelProvider::singleton().postMessageToRemote(WTF::move(message), identifier);
    });
}

auto MessagePortDirectDelivery::post(MessageWithMessagePorts&& message, const MessagePortIdentifier& from, const MessagePortIdentifier& to, MessagePortChannelProvider& provider) -> PostResult
{
    // The provider of a worker or worklet thread posts on the main thread, so calling it under the lock cannot take allMessagePortsLock.
    ASSERT(!isMainThread());
    Locker locker { m_lock };
    auto sender = m_ports.find(from);
    auto receiver = m_ports.find(to);

    // Posting under the lock keeps this message ahead of the messages of a later pairing.
    if (sender == m_ports.end() || receiver == m_ports.end()) {
        provider.postMessageToRemote(WTF::move(message), to);
        return PostResult::None;
    }

    bool didPair = !sender->value.pairing;
    if (didPair)
        sender->value.pairing = receiver->value.pairing = ++m_lastPairing;
    bool receiverIsWaiting = receiver->value.isReady && receiver->value.messages.isEmpty();
    receiver->value.messages.append(WTF::move(message));

    if (didPair)
        return PostResult::Paired;
    return receiverIsWaiting ? PostResult::NotifyReceiver : PostResult::None;
}

std::expected<Vector<MessageWithMessagePorts>, uint64_t> MessagePortDirectDelivery::takeMessages(const MessagePortIdentifier& identifier, uint64_t pairingOfFinishedTake)
{
    Locker locker { m_lock };
    auto port = m_ports.find(identifier);
    if (port == m_ports.end())
        return makeUnexpected(0);
    if (pairingOfFinishedTake && pairingOfFinishedTake == port->value.pairing)
        port->value.isReady = true;
    if (!port->value.isReady)
        return makeUnexpected(port->value.pairing);
    return std::exchange(port->value.messages, { });
}

} // namespace WebCore
