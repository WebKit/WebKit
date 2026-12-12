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
#include <expected>
#include <wtf/Forward.h>
#include <wtf/HashMap.h>
#include <wtf/Lock.h>
#include <wtf/Noncopyable.h>
#include <wtf/Vector.h>

namespace WebCore {

class MessagePortChannelProvider;

// Lets two ports in worker or worklet threads of this process post to each other without the main thread.
class MessagePortDirectDelivery {
    WTF_MAKE_NONCOPYABLE(MessagePortDirectDelivery);
public:
    static MessagePortDirectDelivery& singleton();

    void addPort(const MessagePortIdentifier&);
    void removePort(const MessagePortIdentifier&, const MessagePortIdentifier& remote);

    enum class PostResult : uint8_t { None, NotifyReceiver, Paired };
    PostResult post(MessageWithMessagePorts&&, const MessagePortIdentifier& from, const MessagePortIdentifier& to, MessagePortChannelProvider&);

    // Until the port is ready, returns its current pairing instead of its messages.
    std::expected<Vector<MessageWithMessagePorts>, uint64_t> takeMessages(const MessagePortIdentifier&, uint64_t pairingOfFinishedTake);

private:
    friend class NeverDestroyed<MessagePortDirectDelivery>;
    MessagePortDirectDelivery() = default;

    struct Port {
        uint64_t pairing { 0 };
        bool isReady { false };
        Vector<MessageWithMessagePorts> messages;
    };
    void unpair(Port&, const MessagePortIdentifier&) WTF_REQUIRES_LOCK(m_lock);

    Lock m_lock;
    HashMap<MessagePortIdentifier, Port> m_ports WTF_GUARDED_BY_LOCK(m_lock);
    uint64_t m_lastPairing WTF_GUARDED_BY_LOCK(m_lock) { 0 };
};

} // namespace WebCore
