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

#pragma once

#include "ArgumentCoders.h"
#include "Connection.h"
#include "MessageNames.h"
#include <wtf/Forward.h>
#include <wtf/RefCounted.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/text/StringImpl.h>
#include <wtf/text/StringView.h>


namespace Messages {
namespace TestWithStringImpl {

static inline IPC::ReceiverName messageReceiverName()
{
    return IPC::ReceiverName::TestWithStringImpl;
}

class TestStringImpl {
public:
    using Arguments = std::tuple<RefPtr<StringImpl>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithStringImpl_TestStringImpl; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit TestStringImpl(StringImpl* string)
        : m_string(string)
    {
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_string;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER StringView m_string;
};

class TestStringImplWithReply {
public:
    using Arguments = std::tuple<RefPtr<StringImpl>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithStringImpl_TestStringImplWithReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithStringImpl_TestStringImplWithReplyReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<RefPtr<StringImpl>>;
    using Reply = CompletionHandler<void(RefPtr<StringImpl>&&)>;
    using Promise = WTF::NativePromise<RefPtr<StringImpl>, IPC::Error>;
    explicit TestStringImplWithReply(StringImpl* string)
        : m_string(string)
    {
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_string;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER StringView m_string;
};

class TestStringImplWithReplyReply {
public:
    using Arguments = std::tuple<RefPtr<StringImpl>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithStringImpl_TestStringImplWithReplyReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit TestStringImplWithReplyReply(StringImpl* reply)
        : m_reply(reply)
    {
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_reply;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER StringView m_reply;
};

} // namespace TestWithStringImpl
} // namespace Messages
