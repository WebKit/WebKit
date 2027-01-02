/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "SwiftIPCBridge.h"

#if ENABLE(SWIFT_IPC)

#include "Connection.h"
#include "Encoder.h"
#include "Logging.h"
#include "MessageNames.h"
#include "SharedPreferencesForWebProcess.h"
#include "SwiftIPCFeatures.h"
#include "SwiftMessageReceiver.h"
#include "WebKit-Swift.h"
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Variant.h>
#include <wtf/WorkQueue.h>
#include <wtf/text/WTFString.h>

namespace IPC {

static UniqueRef<Encoder> makeSwiftReplyEncoder(MessageName name, uint64_t destinationID, std::span<const uint8_t> body)
{
    auto encoder = makeUniqueRef<Encoder>(name, destinationID);
    // Swift padded the body for a start at offset 0, so the header must end at a multiple of every alignment it uses.
    ASSERT(!(encoder->span().size() % alignof(uint64_t)));
    encoder->encodeSpan(body);
    return encoder;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(SwiftIPCReceiverRegistration);

Ref<SwiftIPCReceiverRegistration> SwiftIPCReceiverRegistration::create(Ref<Connection>&& connection, ReceiverName receiverName, uint64_t destinationID, Receiver&& receiver)
{
    return adoptRef(*new SwiftIPCReceiverRegistration(WTF::move(connection), receiverName, destinationID, WTF::move(receiver)));
}

SwiftIPCReceiverRegistration::SwiftIPCReceiverRegistration(Ref<Connection>&& connection, ReceiverName receiverName, uint64_t destinationID, Receiver&& receiver)
    : m_connection(WTF::move(connection))
    , m_receiverName(receiverName)
    , m_destinationID(destinationID)
    , m_receiver(WTF::move(receiver))
{
}

// So that the connection's map never names a freed adapter, which is dropped after the removal, with the connection's lock not held.
SwiftIPCReceiverRegistration::~SwiftIPCReceiverRegistration()
{
    remove();
}

// Only edits the connection's map under its lock, so that nothing more is posted.
void SwiftIPCReceiverRegistration::remove()
{
    // A second removal would take out whichever receiver has the name and destination by then.
    if (m_isRemoved.exchange(true))
        return;
    WTF::switchOn(m_receiver,
        [&](const Ref<SwiftMessageReceiver>&) {
            m_connection->removeMessageReceiver(m_receiverName, m_destinationID);
        },
        [&](const Ref<SwiftWorkQueueMessageReceiver>&) {
            m_connection->removeWorkQueueMessageReceiver(m_receiverName, m_destinationID);
        });
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(SwiftIPCConnectionHandle);

Ref<SwiftIPCConnectionHandle> SwiftIPCConnectionHandle::create(Ref<Connection>&& connection, SharedPreferencesFunction&& sharedPreferences)
{
    return adoptRef(*new SwiftIPCConnectionHandle(WTF::move(connection), WTF::move(sharedPreferences)));
}

SwiftIPCConnectionHandle::SwiftIPCConnectionHandle(Ref<Connection>&& connection, SharedPreferencesFunction&& sharedPreferences)
    : m_connection(WTF::move(connection))
    , m_sharedPreferences(WTF::move(sharedPreferences))
{
}

SwiftIPCConnectionHandle::~SwiftIPCConnectionHandle() = default;

std::optional<WebKit::SharedPreferencesForWebProcess> SwiftIPCConnectionHandle::sharedPreferences() const
{
    if (!m_sharedPreferences)
        return std::nullopt;
    return m_sharedPreferences();
}

bool SwiftIPCConnectionHandle::isFeatureEnabled(uint16_t feature) const
{
    auto preferences = sharedPreferences();
    return preferences && swiftIPCIsFeatureEnabled(*preferences, feature);
}

void SwiftIPCConnectionHandle::markDispatchedMessageInvalid(uint16_t messageName, const String& reason) const
{
    RELEASE_LOG_FAULT(IPC, "Invalid message dispatched to a Swift receiver %" PUBLIC_LOG_STRING ": %" PUBLIC_LOG_STRING, description(static_cast<MessageName>(messageName)).characters(), reason);
    // The IPC testing API reads the reason from the connection.
    m_connection->markCurrentlyDispatchedMessageAsInvalid(reason);
}

void SwiftIPCConnectionHandle::reportInvalidMessage(uint16_t messageName, const String& reason) const
{
    auto name = static_cast<MessageName>(messageName);
    RELEASE_LOG_FAULT(IPC, "Invalid message reported by an async handler of a Swift receiver %" PUBLIC_LOG_STRING ": %" PUBLIC_LOG_STRING, description(name).characters(), reason);
    // As Connection::dispatchMessageReceiverMessage treats an invalid message: the dispatch scope it would mark may have ended.
#if ENABLE(IPC_TESTING_API)
    m_connection->setErrorString(reason);
    if (m_connection->ignoreInvalidMessageForTesting())
        return;
#endif
    m_connection->dispatchDidReceiveInvalidMessage(name, { });
}

void SwiftIPCConnectionHandle::sendAsyncReply(uint16_t replyName, uint64_t replyID, std::span<const uint8_t> body) const
{
    auto name = static_cast<MessageName>(replyName);
    ASSERT(messageIsReplyToAsyncWithReply(name));
    m_connection->sendSyncReply(makeSwiftReplyEncoder(name, replyID, body));
}

void SwiftIPCConnectionHandle::sendAsyncReplyCancel(uint64_t replyID) const
{
    m_connection->sendAsyncReplyCancel(AsyncReplyID(replyID));
}

void SwiftIPCConnectionHandle::sendSyncReply(uint64_t syncRequestID, std::span<const uint8_t> body) const
{
    m_connection->sendSyncReply(makeSwiftReplyEncoder(MessageName::SyncMessageReply, syncRequestID, body));
}

void SwiftIPCConnectionHandle::sendSyncReplyCancel(uint64_t syncRequestID) const
{
    m_connection->sendSyncReply(makeUniqueRef<Encoder>(MessageName::CancelSyncMessageReply, syncRequestID));
}

Ref<SwiftIPCReceiverRegistration> SwiftIPCConnectionHandle::addMainThreadReceiver(uint8_t receiverName, uint64_t destinationID)
{
    Ref adapter = SwiftMessageReceiver::create(WebKit::takeIPCDispatchTargetBeingRegistered());
    auto name = static_cast<ReceiverName>(receiverName);
    m_connection->addMessageReceiver(RunLoop::mainSingleton(), adapter, name, destinationID);
    return SwiftIPCReceiverRegistration::create(m_connection.copyRef(), name, destinationID, WTF::move(adapter));
}

Ref<SwiftIPCReceiverRegistration> SwiftIPCConnectionHandle::addWorkQueueReceiver(WorkQueue& queue, uint8_t receiverName, uint64_t destinationID)
{
    Ref adapter = SwiftWorkQueueMessageReceiver::create(WebKit::takeIPCDispatchTargetBeingRegistered());
    auto name = static_cast<ReceiverName>(receiverName);
    // The connection holds the queue until the receiver is removed.
    m_connection->addWorkQueueMessageReceiver(name, queue, adapter, destinationID);
    return SwiftIPCReceiverRegistration::create(m_connection.copyRef(), name, destinationID, WTF::move(adapter));
}

} // namespace IPC

#endif // ENABLE(SWIFT_IPC)
