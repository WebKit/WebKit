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
#include "TestWithSwiftIPC.h"

#endif // !ENABLE(TEST_FEATURE)
#include "ArgumentCoders.h" // NOLINT
#include "Decoder.h" // NOLINT
#include "HandleMessage.h" // NOLINT
#include "SharedPreferencesForWebProcess.h" // NOLINT
#include "TestPoint.h" // NOLINT
#include "TestWithSwiftIPCMessages.h" // NOLINT
#include <WebCore/TestIdentifier.h> // NOLINT
#include <optional> // NOLINT
#include <wtf/Vector.h> // NOLINT
#include <wtf/text/WTFString.h> // NOLINT

#if ENABLE(IPC_TESTING_API)
#include "JSIPCBinding.h"
#endif

namespace WebKit {

#if !ENABLE(TEST_FEATURE)
void TestWithSwiftIPC::didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    auto sharedPreferences = sharedPreferencesForWebProcess();
    UNUSED_VARIABLE(sharedPreferences);
    if (decoder.messageName() == Messages::TestWithSwiftIPC::NoArguments::name()) {
        IPC::handleMessage<Messages::TestWithSwiftIPC::NoArguments>(connection, decoder, this, &TestWithSwiftIPC::noArguments);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::OneArgument::name()) {
        IPC::handleMessage<Messages::TestWithSwiftIPC::OneArgument>(connection, decoder, this, &TestWithSwiftIPC::oneArgument);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::WithAsyncReply::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPC::WithAsyncReply>(connection, decoder, this, &TestWithSwiftIPC::withAsyncReply);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::WithTwoReplies::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPC::WithTwoReplies>(connection, decoder, this, &TestWithSwiftIPC::withTwoReplies);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::WithOptional::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPC::WithOptional>(connection, decoder, this, &TestWithSwiftIPC::withOptional);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::WithEmptyReply::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPC::WithEmptyReply>(connection, decoder, this, &TestWithSwiftIPC::withEmptyReply);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::WithTypes::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPC::WithTypes>(connection, decoder, this, &TestWithSwiftIPC::withTypes);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::WithKeywordNames::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPC::WithKeywordNames>(connection, decoder, this, &TestWithSwiftIPC::withKeywordNames);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::WithArgumentAndReplyListsLongerThanALine::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPC::WithArgumentAndReplyListsLongerThanALine>(connection, decoder, this, &TestWithSwiftIPC::withArgumentAndReplyListsLongerThanALine);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPC::Init::name()) {
        IPC::handleMessage<Messages::TestWithSwiftIPC::Init>(connection, decoder, this, &TestWithSwiftIPC::init);
        return;
    }
#if ENABLE(TEST_CONDITION)
    if (decoder.messageName() == Messages::TestWithSwiftIPC::Conditional::name()) {
        IPC::handleMessage<Messages::TestWithSwiftIPC::Conditional>(connection, decoder, this, &TestWithSwiftIPC::conditional);
        return;
    }
#endif
    if (decoder.messageName() == Messages::TestWithSwiftIPC::Gated::name()) {
        if (!(sharedPreferences && sharedPreferences->testMessageFeatureEnabled)) {
            RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled message endpoint", IPC::description(decoder.messageName()));
            decoder.markInvalid();
            return;
        }
        IPC::handleMessage<Messages::TestWithSwiftIPC::Gated>(connection, decoder, this, &TestWithSwiftIPC::gated);
        return;
    }
    UNUSED_PARAM(connection);
    RELEASE_LOG_ERROR(IPC, "Unhandled message %s (%u) to %" PRIu64, IPC::description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());
    decoder.markInvalid();
}

void TestWithSwiftIPC::didReceiveSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)
{
    ASSERT(isInGPUProcess());
    if (decoder.messageName() == Messages::TestWithSwiftIPC::SynchronousEcho::name()) {
        IPC::handleMessageSynchronous<Messages::TestWithSwiftIPC::SynchronousEcho>(connection, decoder, replyEncoder, this, &TestWithSwiftIPC::synchronousEcho);
        return;
    }
    UNUSED_PARAM(connection);
    UNUSED_PARAM(replyEncoder);
    RELEASE_LOG_ERROR(IPC, "Unhandled synchronous message %s (%u) to %" PRIu64, description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());
    decoder.markInvalid();
}
#endif // !ENABLE(TEST_FEATURE)

} // namespace WebKit

#if ENABLE(IPC_TESTING_API)

namespace IPC {

template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_NoArguments>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::NoArguments::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_OneArgument>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::OneArgument::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithAsyncReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithAsyncReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithAsyncReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithAsyncReply::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTwoReplies>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithTwoReplies::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithTwoReplies>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithTwoReplies::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithOptional>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithOptional::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithOptional>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithOptional::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithEmptyReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithEmptyReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithEmptyReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithEmptyReply::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTypes>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithTypes::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithTypes>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithTypes::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithKeywordNames>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithKeywordNames::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithKeywordNames>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithKeywordNames::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithArgumentAndReplyListsLongerThanALine::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithArgumentAndReplyListsLongerThanALine::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_Init>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::Init::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_SynchronousEcho>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::SynchronousEcho::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_SynchronousEcho>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::SynchronousEcho::ReplyArguments>(globalObject, decoder);
}
#if ENABLE(TEST_CONDITION)
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_Conditional>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::Conditional::Arguments>(globalObject, decoder);
}
#endif
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_Gated>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::Gated::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithAsyncReplyReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithAsyncReplyReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTwoRepliesReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithTwoRepliesReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithOptionalReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithOptionalReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithEmptyReplyReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithEmptyReplyReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTypesReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithTypesReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithKeywordNamesReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithKeywordNamesReply::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPC::WithArgumentAndReplyListsLongerThanALineReply::Arguments>(globalObject, decoder);
}

}

#endif

