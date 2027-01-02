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
#if ENABLE(TEST_FEATURE) && !ENABLE(SWIFT_IPC)
#error "ENABLE(TEST_FEATURE) needs ENABLE(SWIFT_IPC)"
#endif
#if !ENABLE(TEST_FEATURE)
#include "TestWithSwiftIPCEnabledBy.h"

#endif // !ENABLE(TEST_FEATURE)
#include "Decoder.h" // NOLINT
#include "HandleMessage.h" // NOLINT
#include "SharedPreferencesForWebProcess.h" // NOLINT
#include "TestWithSwiftIPCEnabledByMessages.h" // NOLINT

#if ENABLE(IPC_TESTING_API)
#include "JSIPCBinding.h"
#endif

namespace WebKit {

#if !ENABLE(TEST_FEATURE)
void TestWithSwiftIPCEnabledBy::didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    auto sharedPreferences = sharedPreferencesForWebProcess();
    UNUSED_VARIABLE(sharedPreferences);
    if (!sharedPreferences || !(sharedPreferences->testReceiverFeatureEnabled && sharedPreferences->testOtherFeatureEnabled)) {
        RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled message receiver TestWithSwiftIPCEnabledBy", IPC::description(decoder.messageName()));
        decoder.markInvalid();
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPCEnabledBy::Plain::name()) {
        IPC::handleMessage<Messages::TestWithSwiftIPCEnabledBy::Plain>(connection, decoder, this, &TestWithSwiftIPCEnabledBy::plain);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPCEnabledBy::Gated::name()) {
        if (!(sharedPreferences && sharedPreferences->testMessageFeatureEnabled)) {
            RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled message endpoint", IPC::description(decoder.messageName()));
            decoder.markInvalid();
            return;
        }
        IPC::handleMessageAsync<Messages::TestWithSwiftIPCEnabledBy::Gated>(connection, decoder, this, &TestWithSwiftIPCEnabledBy::gated);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPCEnabledBy::GatedByEither::name()) {
        if (!(sharedPreferences && (sharedPreferences->testMessageFeatureEnabled || sharedPreferences->testOtherFeatureEnabled))) {
            RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled message endpoint", IPC::description(decoder.messageName()));
            decoder.markInvalid();
            return;
        }
        IPC::handleMessage<Messages::TestWithSwiftIPCEnabledBy::GatedByEither>(connection, decoder, this, &TestWithSwiftIPCEnabledBy::gatedByEither);
        return;
    }
    UNUSED_PARAM(connection);
    RELEASE_LOG_ERROR(IPC, "Unhandled message %s (%u) to %" PRIu64, IPC::description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());
    decoder.markInvalid();
}
#endif // !ENABLE(TEST_FEATURE)

} // namespace WebKit

#if ENABLE(IPC_TESTING_API)

namespace IPC {

template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_Plain>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCEnabledBy::Plain::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_Gated>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCEnabledBy::Gated::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCEnabledBy_Gated>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCEnabledBy::Gated::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_GatedByEither>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCEnabledBy::GatedByEither::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_GatedReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCEnabledBy::GatedReply::Arguments>(globalObject, decoder);
}

}

#endif

