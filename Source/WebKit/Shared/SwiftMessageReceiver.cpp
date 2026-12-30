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
#include "SwiftMessageReceiver.h"

#if ENABLE(SWIFT_IPC)

#include "Connection.h"
#include "Decoder.h"
#include "Encoder.h"
#include "SwiftIPCBridge.h"
#include "WebKit-Swift.h"
#include <memory>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

namespace IPC {

static SwiftIPCMessageHeader headerOf(Decoder& decoder)
{
    auto name = static_cast<uint16_t>(decoder.messageName());
    if (decoder.isSyncMessage())
        return { name, SwiftIPCExpectedReply::Synchronous, decoder.syncRequestID().toUInt64() };
    if (decoder.isAsyncWithReplyMessage())
        return { name, SwiftIPCExpectedReply::Asynchronous, decoder.asyncReplyID().toUInt64() };
    return { name, SwiftIPCExpectedReply::None, 0 };
}

// The encoder is null unless the message is synchronous.
static void claimReply(Decoder& decoder, UniqueRef<Encoder>* syncReplyEncoder)
{
    if (syncReplyEncoder) {
        // Connection::dispatchMessageReceiverMessage cancels a reply whose encoder is still there.
        std::unique_ptr claimedEncoder = syncReplyEncoder->moveToUniquePtr();
        ASSERT_UNUSED(claimedEncoder, claimedEncoder);
        return;
    }
    ASSERT(decoder.isAsyncWithReplyMessage());
    ASSERT(!decoder.wasHandled());
    decoder.markHandled();
}

static void dispatchToSwift(WebKit::IPCDispatchTarget& target, Decoder& decoder, UniqueRef<Encoder>* syncReplyEncoder)
{
    ASSERT(decoder.isSyncMessage() == !!syncReplyEncoder);

    // In place, not copied: Swift's decoder aligns by address, as Decoder does.
    auto body = decoder.span().subspan(decoder.currentBufferOffset());

    // Swift ends a reply that it claimed, so the connection must not.
    if (target.dispatch(headerOf(decoder), body))
        claimReply(decoder, syncReplyEncoder);
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(SwiftMessageReceiver);

Ref<SwiftMessageReceiver> SwiftMessageReceiver::create(WebKit::IPCDispatchTarget&& target)
{
    return adoptRef(*new SwiftMessageReceiver(WTF::move(target)));
}

SwiftMessageReceiver::SwiftMessageReceiver(WebKit::IPCDispatchTarget&& target)
    : m_target(WTF::makeUniqueWithoutFastMallocCheck<WebKit::IPCDispatchTarget>(WTF::move(target)))
{
}

// Every function the connection posts holds a reference until it has run, so no dispatch can follow this.
SwiftMessageReceiver::~SwiftMessageReceiver() = default;

void SwiftMessageReceiver::didReceiveMessage(Connection&, Decoder& decoder)
{
    dispatchToSwift(*m_target, decoder, nullptr);
}

void SwiftMessageReceiver::didReceiveSyncMessage(Connection&, Decoder& decoder, UniqueRef<Encoder>& replyEncoder)
{
    // UniqueRef's operator& gives the encoder.
    dispatchToSwift(*m_target, decoder, std::addressof(replyEncoder));
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(SwiftWorkQueueMessageReceiver);

Ref<SwiftWorkQueueMessageReceiver> SwiftWorkQueueMessageReceiver::create(WebKit::IPCDispatchTarget&& target)
{
    return adoptRef(*new SwiftWorkQueueMessageReceiver(WTF::move(target)));
}

SwiftWorkQueueMessageReceiver::SwiftWorkQueueMessageReceiver(WebKit::IPCDispatchTarget&& target)
    : m_target(WTF::makeUniqueWithoutFastMallocCheck<WebKit::IPCDispatchTarget>(WTF::move(target)))
{
}

// As for SwiftMessageReceiver.
SwiftWorkQueueMessageReceiver::~SwiftWorkQueueMessageReceiver() = default;

void SwiftWorkQueueMessageReceiver::didReceiveMessage(Connection&, Decoder& decoder)
{
    dispatchToSwift(*m_target, decoder, nullptr);
}

void SwiftWorkQueueMessageReceiver::didReceiveSyncMessage(Connection&, Decoder& decoder, UniqueRef<Encoder>& replyEncoder)
{
    dispatchToSwift(*m_target, decoder, std::addressof(replyEncoder));
}

} // namespace IPC

#endif // ENABLE(SWIFT_IPC)
