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

#include "MessagePort.h"
#include "MessagePortChannelProvider.h"
#include "ScriptExecutionContext.h"
#include <wtf/Borrow.h>
#include <wtf/HashMap.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

// Only taken to add or remove a port, never to post.
static Lock registryLock;
static HashMap<MessagePortIdentifier, Ref<MessagePortDirectDelivery>>& registry() WTF_REQUIRES_LOCK(registryLock)
{
    static NeverDestroyed<HashMap<MessagePortIdentifier, Ref<MessagePortDirectDelivery>>> map;
    return map;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(MessagePortDirectDelivery);

MessagePortDirectDelivery::MessagePortDirectDelivery(const MessagePortIdentifier& identifier, const MessagePortIdentifier& remote)
    : m_ports { Port { identifier }, Port { remote } }
{
}

Ref<MessagePortDirectDelivery> MessagePortDirectDelivery::addPort(MessagePort& messagePort, ScriptExecutionContextIdentifier context)
{
    auto& identifier = messagePort.identifier();
    RefPtr<MessagePortDirectDelivery> delivery;
    {
        Locker locker { registryLock };
        auto iterator = registry().find(messagePort.remoteIdentifier());
        if (iterator != registry().end())
            delivery = iterator->value.ptr();
        else
            delivery = adoptRef(*new MessagePortDirectDelivery(identifier, messagePort.remoteIdentifier()));
        auto result = registry().add(identifier, *delivery);
        ASSERT_UNUSED(result, result.isNewEntry);
    }

    Locker locker { delivery->m_lock };
    auto& port = delivery->port(identifier);
    ASSERT(!port.isPresent());
    port.port = ThreadSafeWeakPtr { messagePort };
    port.context = context;
    return delivery.releaseNonNull();
}

void MessagePortDirectDelivery::removePort(const MessagePortIdentifier& identifier, MessagePortRemovalReason reason)
{
    {
        Locker locker { m_lock };
        auto& port = this->port(identifier);
        ASSERT(port.isPresent());

        // All messages go back to MessagePortChannelProvider, except those to a closed port.
        // Those are dropped, unless they carry ports, which MessagePortChannelProvider then closes.
        m_pairing = std::nullopt;
        unpair(remote(identifier));
        if (reason == MessagePortRemovalReason::Closed) {
            port.messages.removeAllMatching([](auto& message) {
                return message.transferredPorts.isEmpty();
            });
        }
        unpair(port);
        port.port = nullptr;
        port.context = std::nullopt;
    }

    Locker locker { registryLock };
    auto iterator = registry().find(identifier);
    ASSERT(iterator != registry().end() && iterator->value.ptr() == this);
    registry().remove(iterator);
}

auto MessagePortDirectDelivery::port(const MessagePortIdentifier& identifier) -> Port&
{
    ASSERT(m_ports[0].identifier == identifier || m_ports[1].identifier == identifier);
    return m_ports[0].identifier == identifier ? m_ports[0] : m_ports[1];
}

auto MessagePortDirectDelivery::remote(const MessagePortIdentifier& identifier) -> Port&
{
    ASSERT(m_ports[0].identifier == identifier || m_ports[1].identifier == identifier);
    return m_ports[0].identifier == identifier ? m_ports[1] : m_ports[0];
}

// Undelivered direct messages go back to MessagePortChannelProvider, ahead of any later ones.
void MessagePortDirectDelivery::unpair(Port& port)
{
    port.isReady = false;
    if (port.messages.isEmpty())
        return;
    callOnMainThread([messages = std::exchange(port.messages, { }), identifier = port.identifier] mutable {
        for (auto& message : borrow(messages))
            MessagePortChannelProvider::singleton().postMessageToRemote(WTF::move(message), identifier);
    });
}

auto MessagePortDirectDelivery::post(MessageWithMessagePorts&& message, const MessagePortIdentifier& from, MessagePortChannelProvider& provider) -> PostResult
{
    // Calling the provider under the lock is safe, it only queues a main thread task (even on the main thread).
    ThreadSafeWeakPtr<MessagePort> receiverToNotify;
    std::optional<ScriptExecutionContextIdentifier> receiverContext;
    bool didPair = false;
    {
        Locker locker { m_lock };
        ASSERT(port(from).isPresent());
        auto& receiver = remote(from);

        // Posting under the lock keeps this message ahead of the messages of a later pairing.
        if (!receiver.isPresent()) {
            provider.postMessageToRemote(WTF::move(message), receiver.identifier);
            return PostResult::Posted;
        }

        didPair = !m_pairing;
        if (didPair)
            m_pairing = MessagePortPairingIdentifier::generate();
        bool receiverIsWaiting = receiver.isReady && receiver.messages.isEmpty();
        receiver.messages.append(WTF::move(message));
        if (!didPair && !receiverIsWaiting)
            return PostResult::Posted;
        receiverToNotify = receiver.port;
        receiverContext = receiver.context;
    }

    ScriptExecutionContext::ensureOnContextThread(*receiverContext, [receiver = WTF::move(receiverToNotify)](auto&) {
        if (RefPtr port = receiver)
            port->messageAvailable();
    });
    return didPair ? PostResult::Paired : PostResult::Posted;
}

Variant<Vector<MessageWithMessagePorts>, MessagePortDirectDelivery::NotReady> MessagePortDirectDelivery::takeMessages(const MessagePortIdentifier& identifier)
{
    Locker locker { m_lock };
    auto& port = this->port(identifier);
    if (!port.isReady)
        return NotReady { m_pairing };
    return std::exchange(port.messages, { });
}

Vector<MessageWithMessagePorts> MessagePortDirectDelivery::takeMessagesAfterProviderTake(const MessagePortIdentifier& identifier, MessagePortPairingIdentifier pairing)
{
    Locker locker { m_lock };
    // If unpaired in the meantime, the port takes from MessagePortChannelProvider again.
    if (m_pairing != pairing)
        return { };
    auto& port = this->port(identifier);
    port.isReady = true;
    return std::exchange(port.messages, { });
}

#if ASSERT_ENABLED
bool MessagePortDirectDelivery::isReady(const MessagePortIdentifier& identifier)
{
    RefPtr<MessagePortDirectDelivery> delivery;
    {
        Locker locker { registryLock };
        auto iterator = registry().find(identifier);
        if (iterator == registry().end())
            return false;
        delivery = iterator->value.ptr();
    }
    Locker locker { delivery->m_lock };
    return delivery->port(identifier).isReady;
}
#endif

} // namespace WebCore
