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
#include "TestWithSwiftIPCStream.h"

#endif // !ENABLE(TEST_FEATURE)
#include "ArgumentCoders.h" // NOLINT
#include "Decoder.h" // NOLINT
#include "HandleMessage.h" // NOLINT
#include "TestWithSwiftIPCStreamMessages.h" // NOLINT
#include <wtf/Vector.h> // NOLINT
#include <wtf/text/WTFString.h> // NOLINT

#if ENABLE(IPC_TESTING_API)
#include "JSIPCBinding.h"
#endif

namespace WebKit {

#if !ENABLE(TEST_FEATURE)
void TestWithSwiftIPCStream::didReceiveStreamMessage(IPC::StreamServerConnection& connection, IPC::Decoder& decoder)
{
    if (decoder.messageName() == Messages::TestWithSwiftIPCStream::Draw::name()) {
        IPC::handleMessage<Messages::TestWithSwiftIPCStream::Draw>(connection, decoder, this, &TestWithSwiftIPCStream::draw);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPCStream::Finish::name()) {
        IPC::handleMessageAsync<Messages::TestWithSwiftIPCStream::Finish>(connection, decoder, this, &TestWithSwiftIPCStream::finish);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPCStream::SetLabel::name()) {
        IPC::handleMessage<Messages::TestWithSwiftIPCStream::SetLabel>(connection, decoder, this, &TestWithSwiftIPCStream::setLabel);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPCStream::ReadBack::name()) {
        IPC::handleMessageSynchronous<Messages::TestWithSwiftIPCStream::ReadBack>(connection, decoder, this, &TestWithSwiftIPCStream::readBack);
        return;
    }
    if (decoder.messageName() == Messages::TestWithSwiftIPCStream::ReadBackOutOfStream::name()) {
        IPC::handleMessageSynchronous<Messages::TestWithSwiftIPCStream::ReadBackOutOfStream>(connection, decoder, this, &TestWithSwiftIPCStream::readBackOutOfStream);
        return;
    }
    RELEASE_LOG_ERROR(IPC, "Unhandled stream message %s (%u) to %" PRIu64, IPC::description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());
    decoder.markInvalid();
}
#endif // !ENABLE(TEST_FEATURE)

} // namespace WebKit

#if ENABLE(IPC_TESTING_API)

namespace IPC {

template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_Draw>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::Draw::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_ReadBack>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::ReadBack::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCStream_ReadBack>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::ReadBack::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::ReadBackOutOfStream::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::ReadBackOutOfStream::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_Finish>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::Finish::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCStream_Finish>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::Finish::ReplyArguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_SetLabel>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::SetLabel::Arguments>(globalObject, decoder);
}
template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_FinishReply>(JSC::JSGlobalObject* globalObject, Decoder& decoder)
{
    return jsValueForDecodedArguments<Messages::TestWithSwiftIPCStream::FinishReply::Arguments>(globalObject, decoder);
}

}

#endif

