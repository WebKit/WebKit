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
#include "Shared/WebKit-Swift.h" // NOLINT
#else // ENABLE(SWIFT_TEST_CONDITION)
#include "TestWithStreamSwiftTypes.h"

#endif // ENABLE(SWIFT_TEST_CONDITION)
#include "ArgumentCoders.h" // NOLINT
#include "Decoder.h" // NOLINT
#include "HandleMessage.h" // NOLINT
#include "SharedPreferencesForWebProcess.h" // NOLINT
#include "TestWithStreamSwiftTypesMessages.h" // NOLINT
#include <WebCore/FrameIdentifier.h> // NOLINT
#include <wtf/Vector.h> // NOLINT
#include <wtf/text/WTFString.h> // NOLINT

#if ENABLE(IPC_TESTING_API)
#include "JSIPCBinding.h"
#endif

namespace WebKit {

#if ENABLE(SWIFT_TEST_CONDITION)
void TestWithStreamSwiftTypesMessageForwarder::didReceiveStreamMessage(IPC::StreamServerConnection& connection, IPC::Decoder& decoder)
#else // ENABLE(SWIFT_TEST_CONDITION)
void TestWithStreamSwiftTypes::didReceiveStreamMessage(IPC::StreamServerConnection& connection, IPC::Decoder& decoder)
#endif // ENABLE(SWIFT_TEST_CONDITION)
{
#if ENABLE(SWIFT_TEST_CONDITION)
    auto target = getMessageTarget();
    if (!target) {
        decoder.markInvalid();
        return;
    }
    auto sharedPreferences = target->sharedPreferencesForWebProcess();
#else // ENABLE(SWIFT_TEST_CONDITION)
    auto sharedPreferences = sharedPreferencesForWebProcess();
#endif // ENABLE(SWIFT_TEST_CONDITION)
    UNUSED_VARIABLE(sharedPreferences);
    if (!sharedPreferences || !sharedPreferences->someFeature) {
        RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled message receiver TestWithStreamSwiftTypes", IPC::description(decoder.messageName()));
        decoder.markInvalid();
        return;
    }
    if (decoder.messageName() == Messages::TestWithStreamSwiftTypes::Detect::name()) {
#if ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleSwiftMessageAsync<Messages::TestWithStreamSwiftTypes::Detect>(connection, decoder, m_handler.get(), &TestWithStreamSwiftTypesTargetHolder::dispatchDetect);
#else // ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleMessageAsync<Messages::TestWithStreamSwiftTypes::Detect>(connection, decoder, this, &TestWithStreamSwiftTypes::detect);
#endif // ENABLE(SWIFT_TEST_CONDITION)
        return;
    }
    if (decoder.messageName() == Messages::TestWithStreamSwiftTypes::SendValue::name()) {
#if ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleSwiftMessage<Messages::TestWithStreamSwiftTypes::SendValue>(connection, decoder, m_handler.get(), &TestWithStreamSwiftTypesTargetHolder::dispatchSendValue);
#else // ENABLE(SWIFT_TEST_CONDITION)
        IPC::handleMessage<Messages::TestWithStreamSwiftTypes::SendValue>(connection, decoder, this, &TestWithStreamSwiftTypes::sendValue);
#endif // ENABLE(SWIFT_TEST_CONDITION)
        return;
    }
    RELEASE_LOG_ERROR(IPC, "Unhandled stream message %s (%u) to %" PRIu64, IPC::description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());
    decoder.markInvalid();
}
#if ENABLE(SWIFT_TEST_CONDITION)

static std::unique_ptr<TestWithStreamSwiftTypesTargetHolder> makeTestWithStreamSwiftTypesTargetHolderUniquePtr(TestWithStreamSwiftTypesTargetHolder* WTF_NONNULL handler)
{
    auto newRef = _impl::_impl_TestWithStreamSwiftTypesTargetHolder::makeRetained(handler);
    return WTF::makeUniqueWithoutFastMallocCheck<TestWithStreamSwiftTypesTargetHolder>(newRef);
}

TestWithStreamSwiftTypesMessageForwarder::TestWithStreamSwiftTypesMessageForwarder(TestWithStreamSwiftTypesTargetHolder* WTF_NONNULL target)
    : m_handler(makeTestWithStreamSwiftTypesTargetHolderUniquePtr(target))
{
}

std::unique_ptr<TestWithStreamSwiftTypes> TestWithStreamSwiftTypesMessageForwarder::getMessageTarget()
{
    auto target = m_handler->getMessageTarget();
    if (target)
        return WTF::makeUniqueWithoutFastMallocCheck<TestWithStreamSwiftTypes>(target.get());
    return nullptr;
}

TestWithStreamSwiftTypesMessageForwarder::~TestWithStreamSwiftTypesMessageForwarder()
{
}

#endif // ENABLE(SWIFT_TEST_CONDITION)

} // namespace WebKit
#if ENABLE(SWIFT_TEST_CONDITION)
#endif // ENABLE(SWIFT_TEST_CONDITION)

#if ENABLE(IPC_TESTING_API)

namespace IPC {

template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithStreamSwiftTypes_Detect>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithStreamSwiftTypes::Detect::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithStreamSwiftTypes_Detect>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithStreamSwiftTypes::Detect::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithStreamSwiftTypes_SendValue>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithStreamSwiftTypes::SendValue::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithStreamSwiftTypes_DetectReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithStreamSwiftTypes::DetectReply::Arguments>(globalObject, decoder);
}

}

#endif

