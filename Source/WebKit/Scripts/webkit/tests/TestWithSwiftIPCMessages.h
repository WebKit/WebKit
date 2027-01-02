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
#include <optional>
#include <wtf/Forward.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebKit {
class TestPoint;
}

namespace Messages {
namespace TestWithSwiftIPC {

static inline IPC::ReceiverName messageReceiverName()
{
#if ASSERT_ENABLED
    static std::once_flag onceFlag;
    std::call_once(
        onceFlag,
        [&] {
            ASSERT(isInGPUProcess());
        }
    );
#endif
    return IPC::ReceiverName::TestWithSwiftIPC;
}

class NoArguments {
public:
    using Arguments = std::tuple<>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_NoArguments; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    NoArguments()
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
    }

private:
};

class OneArgument {
public:
    using Arguments = std::tuple<uint32_t>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_OneArgument; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit OneArgument(uint32_t value)
        : m_value(value)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_value;
    }

private:
    uint32_t m_value;
};

class WithAsyncReply {
public:
    using Arguments = std::tuple<uint32_t>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithAsyncReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithSwiftIPC_WithAsyncReplyReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<uint32_t>;
    using Reply = CompletionHandler<void(uint32_t)>;
    using Promise = WTF::NativePromise<uint32_t, IPC::Error>;
    explicit WithAsyncReply(uint32_t value)
        : m_value(value)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_value;
    }

private:
    uint32_t m_value;
};

class WithTwoReplies {
public:
    using Arguments = std::tuple<String>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithTwoReplies; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithSwiftIPC_WithTwoRepliesReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<bool, Vector<uint32_t>>;
    using Reply = CompletionHandler<void(bool, Vector<uint32_t>&&)>;
    using Promise = WTF::NativePromise<std::tuple<bool, Vector<uint32_t>>, IPC::Error>;
    explicit WithTwoReplies(const String& text)
        : m_text(text)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_text;
    }

private:
    const String& m_text;
};

class WithOptional {
public:
    using Arguments = std::tuple<std::optional<uint64_t>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithOptional; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithSwiftIPC_WithOptionalReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<std::optional<String>>;
    using Reply = CompletionHandler<void(std::optional<String>&&)>;
    using Promise = WTF::NativePromise<std::optional<String>, IPC::Error>;
    explicit WithOptional(const std::optional<uint64_t>& value)
        : m_value(value)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_value;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER const std::optional<uint64_t>& m_value;
};

class WithEmptyReply {
public:
    using Arguments = std::tuple<>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithEmptyReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithSwiftIPC_WithEmptyReplyReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<>;
    using Reply = CompletionHandler<void()>;
    using Promise = WTF::NativePromise<void, IPC::Error>;
    WithEmptyReply()
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
    }

private:
};

class WithTypes {
public:
    using Arguments = std::tuple<WebKit::TestPoint, Vector<WebCore::TestIdentifier>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithTypes; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithSwiftIPC_WithTypesReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<std::optional<WebKit::TestPoint>>;
    using Reply = CompletionHandler<void(std::optional<WebKit::TestPoint>&&)>;
    using Promise = WTF::NativePromise<std::optional<WebKit::TestPoint>, IPC::Error>;
    WithTypes(const WebKit::TestPoint& point, const Vector<WebCore::TestIdentifier>& identifiers)
        : m_point(point)
        , m_identifiers(identifiers)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_point;
        SUPPRESS_FORWARD_DECL_ARG encoder << m_identifiers;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER const WebKit::TestPoint& m_point;
    SUPPRESS_FORWARD_DECL_MEMBER const Vector<WebCore::TestIdentifier>& m_identifiers;
};

class WithKeywordNames {
public:
    using Arguments = std::tuple<uint32_t, bool, String>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithKeywordNames; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithSwiftIPC_WithKeywordNamesReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<String, bool>;
    using Reply = CompletionHandler<void(String&&, bool)>;
    using Promise = WTF::NativePromise<std::tuple<String, bool>, IPC::Error>;
    WithKeywordNames(uint32_t protocol, bool in, const String& name)
        : m_protocol(protocol)
        , m_in(in)
        , m_name(name)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_protocol;
        encoder << m_in;
        encoder << m_name;
    }

private:
    uint32_t m_protocol;
    bool m_in;
    const String& m_name;
};

class WithArgumentAndReplyListsLongerThanALine {
public:
    using Arguments = std::tuple<WebKit::TestPoint, Vector<WebCore::TestIdentifier>, std::optional<WebKit::TestPoint>, Vector<std::optional<uint64_t>>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply; }
    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<std::optional<WebKit::TestPoint>, Vector<WebCore::TestIdentifier>, bool>;
    using Reply = CompletionHandler<void(std::optional<WebKit::TestPoint>&&, Vector<WebCore::TestIdentifier>&&, bool)>;
    using Promise = WTF::NativePromise<std::tuple<std::optional<WebKit::TestPoint>, Vector<WebCore::TestIdentifier>, bool>, IPC::Error>;
    WithArgumentAndReplyListsLongerThanALine(const WebKit::TestPoint& pointToBeWrapped, const Vector<WebCore::TestIdentifier>& identifiersToBeWrapped, const std::optional<WebKit::TestPoint>& optionalPointToBeWrapped, const Vector<std::optional<uint64_t>>& optionalValuesToBeWrapped)
        : m_pointToBeWrapped(pointToBeWrapped)
        , m_identifiersToBeWrapped(identifiersToBeWrapped)
        , m_optionalPointToBeWrapped(optionalPointToBeWrapped)
        , m_optionalValuesToBeWrapped(optionalValuesToBeWrapped)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_pointToBeWrapped;
        SUPPRESS_FORWARD_DECL_ARG encoder << m_identifiersToBeWrapped;
        SUPPRESS_FORWARD_DECL_ARG encoder << m_optionalPointToBeWrapped;
        SUPPRESS_FORWARD_DECL_ARG encoder << m_optionalValuesToBeWrapped;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER const WebKit::TestPoint& m_pointToBeWrapped;
    SUPPRESS_FORWARD_DECL_MEMBER const Vector<WebCore::TestIdentifier>& m_identifiersToBeWrapped;
    SUPPRESS_FORWARD_DECL_MEMBER const std::optional<WebKit::TestPoint>& m_optionalPointToBeWrapped;
    SUPPRESS_FORWARD_DECL_MEMBER const Vector<std::optional<uint64_t>>& m_optionalValuesToBeWrapped;
};

class Init {
public:
    using Arguments = std::tuple<>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_Init; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    Init()
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
    }

private:
};

class SynchronousEcho {
public:
    using Arguments = std::tuple<uint32_t>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_SynchronousEcho; }
    static constexpr bool isSync = true;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;
    using ReplyArguments = std::tuple<uint32_t>;
    using Reply = CompletionHandler<void(uint32_t)>;
    explicit SynchronousEcho(uint32_t value)
        : m_value(value)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_value;
    }

private:
    uint32_t m_value;
};

#if ENABLE(TEST_CONDITION)
class Conditional {
public:
    using Arguments = std::tuple<uint8_t>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_Conditional; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit Conditional(uint8_t value)
        : m_value(value)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_value;
    }

private:
    uint8_t m_value;
};
#endif

class Gated {
public:
    using Arguments = std::tuple<uint16_t>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_Gated; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit Gated(uint16_t value)
        : m_value(value)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_value;
    }

private:
    uint16_t m_value;
};

class WithAsyncReplyReply {
public:
    using Arguments = std::tuple<uint32_t>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithAsyncReplyReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit WithAsyncReplyReply(uint32_t result)
        : m_result(result)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_result;
    }

private:
    uint32_t m_result;
};

class WithTwoRepliesReply {
public:
    using Arguments = std::tuple<bool, Vector<uint32_t>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithTwoRepliesReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    WithTwoRepliesReply(bool ok, const Vector<uint32_t>& values)
        : m_ok(ok)
        , m_values(values)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_ok;
        SUPPRESS_FORWARD_DECL_ARG encoder << m_values;
    }

private:
    bool m_ok;
    SUPPRESS_FORWARD_DECL_MEMBER const Vector<uint32_t>& m_values;
};

class WithOptionalReply {
public:
    using Arguments = std::tuple<std::optional<String>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithOptionalReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit WithOptionalReply(const std::optional<String>& text)
        : m_text(text)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_text;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER const std::optional<String>& m_text;
};

class WithEmptyReplyReply {
public:
    using Arguments = std::tuple<>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithEmptyReplyReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    WithEmptyReplyReply()
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
    }

private:
};

class WithTypesReply {
public:
    using Arguments = std::tuple<std::optional<WebKit::TestPoint>>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithTypesReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    explicit WithTypesReply(const std::optional<WebKit::TestPoint>& point)
        : m_point(point)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_point;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER const std::optional<WebKit::TestPoint>& m_point;
};

class WithKeywordNamesReply {
public:
    using Arguments = std::tuple<String, bool>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithKeywordNamesReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    WithKeywordNamesReply(const String& as, bool is)
        : m_as(as)
        , m_is(is)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_as;
        encoder << m_is;
    }

private:
    const String& m_as;
    bool m_is;
};

class WithArgumentAndReplyListsLongerThanALineReply {
public:
    using Arguments = std::tuple<std::optional<WebKit::TestPoint>, Vector<WebCore::TestIdentifier>, bool>;

    static constexpr IPC::MessageName name() { return IPC::MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply; }
    static constexpr bool isSync = false;
    static constexpr bool canDispatchOutOfOrder = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr bool deferSendingIfSuspended = false;

    WithArgumentAndReplyListsLongerThanALineReply(const std::optional<WebKit::TestPoint>& replyPointToBeWrapped, const Vector<WebCore::TestIdentifier>& replyIdentifiersToBeWrapped, bool replyFlagToBeWrapped)
        : m_replyPointToBeWrapped(replyPointToBeWrapped)
        , m_replyIdentifiersToBeWrapped(replyIdentifiersToBeWrapped)
        , m_replyFlagToBeWrapped(replyFlagToBeWrapped)
    {
        ASSERT(isInWebProcess());
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        SUPPRESS_FORWARD_DECL_ARG encoder << m_replyPointToBeWrapped;
        SUPPRESS_FORWARD_DECL_ARG encoder << m_replyIdentifiersToBeWrapped;
        encoder << m_replyFlagToBeWrapped;
    }

private:
    SUPPRESS_FORWARD_DECL_MEMBER const std::optional<WebKit::TestPoint>& m_replyPointToBeWrapped;
    SUPPRESS_FORWARD_DECL_MEMBER const Vector<WebCore::TestIdentifier>& m_replyIdentifiersToBeWrapped;
    bool m_replyFlagToBeWrapped;
};

} // namespace TestWithSwiftIPC
} // namespace Messages
