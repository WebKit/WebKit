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
#include "Shared/WebKit-Swift.h" // NOLINT
#include "ArgumentCoders.h" // NOLINT
#include "Decoder.h" // NOLINT
#include "HandleMessage.h" // NOLINT
#include "SessionState.h" // NOLINT
#include "TestWithSwiftMessages.h" // NOLINT
#include <WebCore/FrameIdentifier.h> // NOLINT
#include <wtf/Ref.h> // NOLINT

#if ENABLE(IPC_TESTING_API)
#include "JSIPCBinding.h"
#endif

namespace WebKit {

void TestWithSwiftMessageForwarder::didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    auto target = getMessageTarget();
    if (!target) {
        FATAL("Something is keeping a reference to the message forwarder");
        decoder.markInvalid();
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwift::TestAsyncMessage::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwift::TestAsyncMessage>(connection, decoder, m_handler.get(), &TestWithSwiftWeakRef::dispatchTestAsyncMessage);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwift::TestMessageWithAliasedParameter::name()) {
        IPC::handleMessage<Messages::TestWithSwift::TestMessageWithAliasedParameter>(connection, decoder, m_handler.get(), &TestWithSwiftWeakRef::dispatchTestMessageWithAliasedParameter);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwift::TestThrowingMessageWithoutReply::name()) {
        IPC::handleMessage<Messages::TestWithSwift::TestThrowingMessageWithoutReply>(connection, decoder, m_handler.get(), &TestWithSwiftWeakRef::dispatchTestThrowingMessageWithoutReply);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwift::TestMessageWithEmptyReply::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwift::TestMessageWithEmptyReply>(connection, decoder, m_handler.get(), &TestWithSwiftWeakRef::dispatchTestMessageWithEmptyReply);
        return;
    }
    UNUSED_PARAM(connection);
    RELEASE_LOG_ERROR(IPC, "Unhandled message %s to %" PRIu64, IPC::description(decoder.messageName()).characters(), decoder.destinationID());
    decoder.markInvalid();
}

void TestWithSwiftMessageForwarder::didReceiveSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)
{
    auto target = getMessageTarget();
    if (!target) {
        FATAL("Something is keeping a reference to the message forwarder");
        decoder.markInvalid();
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwift::TestSyncMessage::name()) {
        IPC::handleMessageSynchronous<Messages::TestWithSwift::TestSyncMessage>(connection, decoder, replyEncoder, m_handler.get(), &TestWithSwiftWeakRef::dispatchTestSyncMessage);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwift::TestThrowingMessageWithReply::name()) {
        IPC::handleMessageSynchronous<Messages::TestWithSwift::TestThrowingMessageWithReply>(connection, decoder, replyEncoder, m_handler.get(), &TestWithSwiftWeakRef::dispatchTestThrowingMessageWithReply);
        return;
    }
    UNUSED_PARAM(connection);
    UNUSED_PARAM(replyEncoder);
    RELEASE_LOG_ERROR(IPC, "Unhandled synchronous message %s to %" PRIu64, description(decoder.messageName()).characters(), decoder.destinationID());
    decoder.markInvalid();
}

static std::unique_ptr<TestWithSwiftWeakRef> makeTestWithSwiftWeakRefUniquePtr(TestWithSwiftWeakRef* WTF_NONNULL handler)
{
    auto newRef = _impl::_impl_TestWithSwiftWeakRef::makeRetained(handler);
    return WTF::makeUniqueWithoutFastMallocCheck<TestWithSwiftWeakRef>(newRef);
}

TestWithSwiftMessageForwarder::TestWithSwiftMessageForwarder(TestWithSwiftWeakRef* WTF_NONNULL target)
    : m_handler(makeTestWithSwiftWeakRefUniquePtr(target))
{
}

std::unique_ptr<TestWithSwift> TestWithSwiftMessageForwarder::getMessageTarget()
{
#if USE(SWIFT_EMBEDDED)
    if (void* target = m_handler->getRetainedMessageTarget())
        return WTF::makeUniqueWithoutFastMallocCheck<TestWithSwift>(_impl::_impl_TestWithSwift::makeRetained(target));
#else
    auto target = m_handler->getMessageTarget();
    if (target)
        return WTF::makeUniqueWithoutFastMallocCheck<TestWithSwift>(target.get());
#endif
    return nullptr;
}

TestWithSwiftMessageForwarder::~TestWithSwiftMessageForwarder()
{
}


} // namespace WebKit

namespace CompletionHandlers {
namespace TestWithSwift {

void completeWithDefaultReply(TestAsyncMessageCompletionHandler& completionHandler)
{
    IPC::Connection::cancelReply<Messages::TestWithSwift::TestAsyncMessage>(*completionHandler);
}

void completeWithDefaultReply(TestMessageWithEmptyReplyCompletionHandler& completionHandler)
{
    IPC::Connection::cancelReply<Messages::TestWithSwift::TestMessageWithEmptyReply>(*completionHandler);
}

void complete(TestAsyncMessageCompletionHandler& completionHandler, uint8_t reply)
{
    (*completionHandler)(reply);
}

} // namespace TestWithSwift
} // namespace CompletionHandlers

#if ENABLE(IPC_TESTING_API)

namespace IPC {

template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestAsyncMessage>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestAsyncMessage::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestAsyncMessage>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestAsyncMessage::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestSyncMessage>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestSyncMessage::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestSyncMessage>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestSyncMessage::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestMessageWithAliasedParameter>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestMessageWithAliasedParameter::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestThrowingMessageWithReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestThrowingMessageWithReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestThrowingMessageWithReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestThrowingMessageWithReply::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestThrowingMessageWithoutReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestThrowingMessageWithoutReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestMessageWithEmptyReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestMessageWithEmptyReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestMessageWithEmptyReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestMessageWithEmptyReply::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestAsyncMessageReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestAsyncMessageReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwift_TestMessageWithEmptyReplyReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwift::TestMessageWithEmptyReplyReply::Arguments>(globalObject, decoder);
}

}

#endif

