/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#if ENABLE(SWIFT_TEST_CONDITION)
#include "Shared/WebKitShared-Swift.h" // NOLINT
#else // ENABLE(SWIFT_TEST_CONDITION)
#include "TestWithSwiftConditionally.h"

#endif // ENABLE(SWIFT_TEST_CONDITION)
#include "Decoder.h" // NOLINT
#include "HandleMessage.h" // NOLINT
#include "TestWithSwiftConditionallyMessages.h" // NOLINT

namespace WebKit {

#if ENABLE(SWIFT_TEST_CONDITION)
void TestWithSwiftConditionallyMessageForwarder::didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder)
#else // ENABLE(SWIFT_TEST_CONDITION)
void TestWithSwiftConditionally::didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder)
#endif // ENABLE(SWIFT_TEST_CONDITION)
{
#if ENABLE(SWIFT_TEST_CONDITION)
    auto target = getMessageTarget();
    if (!target) {
        FATAL("Something is keeping a reference to the message forwarder");
        decoder.markInvalid();
        return;
    }
#endif // ENABLE(SWIFT_TEST_CONDITION)
    if (decoder.messageName() == Messages::TestWithSwiftConditionally::TestAsyncMessage::name()) {
#if ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleMessageAsync<Messages::TestWithSwiftConditionally::TestAsyncMessage>(connection, decoder, m_handler.get(), &WebKitShared::TestWithSwiftConditionallyWeakRef::dispatchTestAsyncMessage);
#else // ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleMessageAsync<Messages::TestWithSwiftConditionally::TestAsyncMessage>(connection, decoder, this, &TestWithSwiftConditionally::testAsyncMessage);
#endif // ENABLE(SWIFT_TEST_CONDITION)
        return;
    }
    UNUSED_PARAM(connection);
    RELEASE_LOG_ERROR(IPC, "Unhandled message %s (%u) to %" PRIu64, IPC::description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());
    decoder.markInvalid();
}

#if ENABLE(SWIFT_TEST_CONDITION)
void TestWithSwiftConditionallyMessageForwarder::didReceiveSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)
#else // ENABLE(SWIFT_TEST_CONDITION)
void TestWithSwiftConditionally::didReceiveSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)
#endif // ENABLE(SWIFT_TEST_CONDITION)
{
#if ENABLE(SWIFT_TEST_CONDITION)
    auto target = getMessageTarget();
    if (!target) {
        FATAL("Something is keeping a reference to the message forwarder");
        decoder.markInvalid();
        return;
    }
#endif // ENABLE(SWIFT_TEST_CONDITION)
    if (decoder.messageName() == Messages::TestWithSwiftConditionally::TestSyncMessage::name()) {
#if ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleMessageSynchronous<Messages::TestWithSwiftConditionally::TestSyncMessage>(connection, decoder, replyEncoder, m_handler.get(), &WebKitShared::TestWithSwiftConditionallyWeakRef::dispatchTestSyncMessage);
#else // ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleMessageSynchronous<Messages::TestWithSwiftConditionally::TestSyncMessage>(connection, decoder, replyEncoder, this, &TestWithSwiftConditionally::testSyncMessage);
#endif // ENABLE(SWIFT_TEST_CONDITION)
        return;
    }
    UNUSED_PARAM(connection);
    UNUSED_PARAM(replyEncoder);
    RELEASE_LOG_ERROR(IPC, "Unhandled synchronous message %s (%u) to %" PRIu64, description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());
    decoder.markInvalid();
}
#if ENABLE(SWIFT_TEST_CONDITION)

static std::unique_ptr<WebKitShared::TestWithSwiftConditionallyWeakRef> makeTestWithSwiftConditionallyWeakRefUniquePtr(WebKitShared::TestWithSwiftConditionallyWeakRef* WTF_NONNULL handler)
{
    auto newRef = WebKitShared::_impl::_impl_TestWithSwiftConditionallyWeakRef::makeRetained(handler);
    return WTF::makeUniqueWithoutFastMallocCheck<WebKitShared::TestWithSwiftConditionallyWeakRef>(newRef);
}

TestWithSwiftConditionallyMessageForwarder::TestWithSwiftConditionallyMessageForwarder(WebKitShared::TestWithSwiftConditionallyWeakRef* WTF_NONNULL target)
    : m_handler(makeTestWithSwiftConditionallyWeakRefUniquePtr(target))
{
}

std::unique_ptr<WebKitShared::TestWithSwiftConditionally> TestWithSwiftConditionallyMessageForwarder::getMessageTarget()
{
    auto target = m_handler->getMessageTarget();
    if (target)
        return WTF::makeUniqueWithoutFastMallocCheck<WebKitShared::TestWithSwiftConditionally>(target.get());
    return nullptr;
}

TestWithSwiftConditionallyMessageForwarder::~TestWithSwiftConditionallyMessageForwarder()
{
}

#endif // ENABLE(SWIFT_TEST_CONDITION)

} // namespace WebKit
#if ENABLE(SWIFT_TEST_CONDITION)

namespace CompletionHandlers {
namespace TestWithSwiftConditionally {

void completeWithDefaultReply(TestAsyncMessageCompletionHandler& completionHandler)
{
    IPC::Connection::cancelReply<Messages::TestWithSwiftConditionally::TestAsyncMessage>(*completionHandler);
}

void complete(TestAsyncMessageCompletionHandler& completionHandler, uint8_t reply)
{
    (*completionHandler)(reply);
}

} // namespace TestWithSwiftConditionally
} // namespace CompletionHandlers
#endif // ENABLE(SWIFT_TEST_CONDITION)

