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

#pragma once

#include <WebCore/MessagePortIdentifier.h>
#include <WebCore/MessageWithMessagePorts.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <array>
#include <wtf/Forward.h>
#include <wtf/Lock.h>
#include <wtf/ObjectIdentifier.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/Variant.h>
#include <wtf/Vector.h>

namespace WebCore {

class MessagePort;
class MessagePortChannelProvider;

struct MessagePortPairingIdentifierType;
using MessagePortPairingIdentifier = AtomicObjectIdentifier<MessagePortPairingIdentifierType>;

enum class MessagePortRemovalReason : bool { Closed, Transferred };

// Lets two ports in workers or worklets of this process post to each other without the main thread.
// Once ready, a port takes only direct messages, so nothing may post to it through MessagePortChannelProvider.
class MessagePortDirectDelivery : public ThreadSafeRefCounted<MessagePortDirectDelivery> {
    WTF_MAKE_TZONE_ALLOCATED(MessagePortDirectDelivery);
public:
    // Both ports of a channel share one object.
    static Ref<MessagePortDirectDelivery> addPort(MessagePort&, ScriptExecutionContextIdentifier);

    void removePort(const MessagePortIdentifier&, MessagePortRemovalReason);

    enum class PostResult : bool { Posted, Paired };
    PostResult post(MessageWithMessagePorts&&, const MessagePortIdentifier& from, MessagePortChannelProvider&);

    struct NotReady {
        std::optional<MessagePortPairingIdentifier> pairing;
    };
    Variant<Vector<MessageWithMessagePorts>, NotReady> takeMessages(const MessagePortIdentifier&);
    // Called after a take from MessagePortChannelProvider that began during this pairing.
    Vector<MessageWithMessagePorts> takeMessagesAfterProviderTake(const MessagePortIdentifier&, MessagePortPairingIdentifier);

#if ASSERT_ENABLED
    static bool isReady(const MessagePortIdentifier&);
#endif

private:
    MessagePortDirectDelivery(const MessagePortIdentifier&, const MessagePortIdentifier& remote);

    struct Port {
        explicit Port(const MessagePortIdentifier& identifier)
            : identifier(identifier)
        {
        }

        bool isPresent() const { return !!context; }

        MessagePortIdentifier identifier;
        bool isReady { false };
        ThreadSafeWeakPtr<MessagePort> port;
        std::optional<ScriptExecutionContextIdentifier> context;
        Vector<MessageWithMessagePorts> messages;
    };
    Port& port(const MessagePortIdentifier&) WTF_REQUIRES_LOCK(m_lock);
    Port& remote(const MessagePortIdentifier&) WTF_REQUIRES_LOCK(m_lock);
    void unpair(Port&) WTF_REQUIRES_LOCK(m_lock);

    Lock m_lock;
    std::array<Port, 2> m_ports WTF_GUARDED_BY_LOCK(m_lock);
    std::optional<MessagePortPairingIdentifier> m_pairing WTF_GUARDED_BY_LOCK(m_lock);
};

} // namespace WebCore
