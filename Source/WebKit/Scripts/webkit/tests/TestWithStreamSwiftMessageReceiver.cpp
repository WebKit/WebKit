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
#include "TestWithStreamSwiftMessages.h" // NOLINT
#include <wtf/text/WTFString.h> // NOLINT

#if ENABLE(IPC_TESTING_API)
#include "JSIPCBinding.h"
#endif

namespace WebKit {

void TestWithStreamSwiftMessageForwarder::didReceiveStreamMessage(IPC::StreamServerConnection& connection, IPC::Decoder& decoder)
{
    auto target = getMessageTarget();
    if (!target) {
        decoder.markInvalid();
        return;
    }
    if (decoder.messageName() == Messages::TestWithStreamSwift::SendString::name()) {
        IPC::handleMessage<Messages::TestWithStreamSwift::SendString>(connection, decoder, m_handler.get(), &TestWithStreamSwiftWeakRef::dispatchSendString);
        return;
    }
    if (decoder.messageName() == Messages::TestWithStreamSwift::SendStringSync::name()) {
        IPC::handleMessageSynchronous<Messages::TestWithStreamSwift::SendStringSync>(connection, decoder, m_handler.get(), &TestWithStreamSwiftWeakRef::dispatchSendStringSync);
        return;
    }
    RELEASE_LOG_ERROR(IPC, "Unhandled stream message %s to %" PRIu64, IPC::description(decoder.messageName()).characters(), decoder.destinationID());
    decoder.markInvalid();
}

static std::unique_ptr<TestWithStreamSwiftWeakRef> makeTestWithStreamSwiftWeakRefUniquePtr(TestWithStreamSwiftWeakRef* WTF_NONNULL handler)
{
    auto newRef = _impl::_impl_TestWithStreamSwiftWeakRef::makeRetained(handler);
    return WTF::makeUniqueWithoutFastMallocCheck<TestWithStreamSwiftWeakRef>(newRef);
}

TestWithStreamSwiftMessageForwarder::TestWithStreamSwiftMessageForwarder(TestWithStreamSwiftWeakRef* WTF_NONNULL target)
    : m_handler(makeTestWithStreamSwiftWeakRefUniquePtr(target))
{
}

std::unique_ptr<TestWithStreamSwift> TestWithStreamSwiftMessageForwarder::getMessageTarget()
{
#if USE(SWIFT_EMBEDDED)
    if (void* target = m_handler->getRetainedMessageTarget())
        return WTF::makeUniqueWithoutFastMallocCheck<TestWithStreamSwift>(_impl::_impl_TestWithStreamSwift::makeRetained(target));
#else
    auto target = m_handler->getMessageTarget();
    if (target)
        return WTF::makeUniqueWithoutFastMallocCheck<TestWithStreamSwift>(target.get());
#endif
    return nullptr;
}

TestWithStreamSwiftMessageForwarder::~TestWithStreamSwiftMessageForwarder()
{
}


} // namespace WebKit

namespace CompletionHandlers {
namespace TestWithStreamSwift {

void completeWithDefaultReply(SendStringSyncCompletionHandler& completionHandler)
{
    IPC::Connection::cancelReply<Messages::TestWithStreamSwift::SendStringSync>(*completionHandler);
}

void complete(SendStringSyncCompletionHandler& completionHandler, int64_t reply)
{
    (*completionHandler)(reply);
}

} // namespace TestWithStreamSwift
} // namespace CompletionHandlers

#if ENABLE(IPC_TESTING_API)

namespace IPC {

template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithStreamSwift_SendString>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithStreamSwift::SendString::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithStreamSwift_SendStringSync>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithStreamSwift::SendStringSync::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithStreamSwift_SendStringSync>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithStreamSwift::SendStringSync::ReplyArguments>(globalObject, decoder);
}

}

#endif

