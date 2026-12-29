/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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

#pragma once

#include "ArgumentCoders.h"
#include "Connection.h"
#include "Decoder.h"
#include "IPCSemaphore.h"
#include "MessageNames.h"
#include "StreamClientConnectionBuffer.h"
#include "StreamServerConnection.h"
#include "WebKitSharedExportMacros.h"
#include <atomic>
#include <wtf/CheckedPtr.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Scope.h>
#include <wtf/SystemTracing.h>
#include <wtf/TZoneMalloc.h>

namespace WebKit {
namespace IPCTestingAPI {
class JSIPCStreamClientConnection;
}
}

namespace IPC {

// A message stream is a half-duplex two-way stream of messages to a between the client and the
// server.
//
// StreamClientConnection can send messages and receive synchronous replies
// through this message stream or through IPC::Connection.
//
// The server will receive messages in order _for the destination messages_.
// The whole IPC::Connection message order is not preserved.
//
// The StreamClientConnection trusts the StreamServerConnection.
class WEBKIT_SHARED_EXPORT StreamClientConnection final : public ThreadSafeRefCounted<StreamClientConnection>, public CanMakeThreadSafeCheckedPtr<StreamClientConnection>, private MessageReceiveQueue {
    WTF_MAKE_TZONE_ALLOCATED(StreamClientConnection);
    WTF_MAKE_NONCOPYABLE(StreamClientConnection);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(StreamClientConnection);
public:
    struct StreamConnectionPair {
        Ref<StreamClientConnection> streamConnection;
        IPC::StreamServerConnection::Handle connectionHandle;
    };

    // The messages from the server are delivered to the caller through the passed IPC::MessageReceiver.
    static std::optional<StreamConnectionPair> create(unsigned bufferSizeLog2, Seconds defaultTimeoutDuration);

    ~StreamClientConnection();

    void setMaxBatchSize(unsigned);

    void open(Connection::Client&, SerialFunctionDispatcher& = RunLoop::currentSingleton());
    // Ensures that all sent messages are receiveable by the receiver.
    Error flushSentMessages();
    // Marks connection invalid, no client references after returns.
    void invalidate();
    // Closes the connection as if the peer had closed it. Marks it invalid,
    // delivers Connection::Client::didClose(). No client references after Connection::Client::didClose() returns.
    void close();

    template<typename T, typename U, typename V>
    Error send(T&& message, ObjectIdentifierGeneric<U, V> destinationID);
    using AsyncReplyID = Connection::AsyncReplyID;
    template<typename T, typename C, typename U, typename V>
    std::optional<AsyncReplyID> sendWithAsyncReply(T&& message, C&& completionHandler, ObjectIdentifierGeneric<U, V> destinationID);
    template<typename T, typename C, typename U, typename V>
    std::optional<AsyncReplyID> sendWithAsyncReplyOnDispatcher(T&& message, GuaranteedSerialFunctionDispatcher&, C&& completionHandler, ObjectIdentifierGeneric<U, V> destinationID);

    template<typename T>
    using SendSyncResult = Connection::SendSyncResult<T>;
    template<typename T, typename U, typename V>
    SendSyncResult<T> sendSync(T&& message, ObjectIdentifierGeneric<U, V> destinationID);
    template<typename T, typename U, typename V>
    Error waitForAndDispatchImmediately(ObjectIdentifierGeneric<U, V> destinationID, OptionSet<WaitForOption> = { });
    template<typename>
    Error waitForAsyncReplyAndDispatchImmediately(AsyncReplyID);
    // Dispatches one async reply of a message declared with ReplyCanDispatchOutOfOrder, a stream message or not. See
    // Connection::waitForAnyAsyncReplyAndDispatchImmediately(). The overload without a timeout uses defaultTimeout().
    // Call on the dispatcher of the connection.
    Error waitForAnyAsyncReplyAndDispatchImmediately();
    Error waitForAnyAsyncReplyAndDispatchImmediately(Timeout);

    // Ensures batched messages are processed sometime in the future. FIXME: Currently distinct from flushSentMessages().
    void flushBatch() { wakeUpServer(WakeUpServer::No); }

    void addWorkQueueMessageReceiver(ReceiverName, WorkQueue&, WorkQueueMessageReceiverBase&, uint64_t destinationID = 0);
    void removeWorkQueueMessageReceiver(ReceiverName, uint64_t destinationID = 0);

    NODELETE StreamClientConnectionBuffer& bufferForTesting() LIFETIME_BOUND;
    NODELETE Connection& connectionForTesting() LIFETIME_BOUND;

    // Returns the timeout moment for current time.
    Timeout defaultTimeout() const { return m_defaultTimeoutDuration; }

    // Returns the timeout duration. Useful for waiting for consistent per-connection amounts with other APIs
    // used in conjunction with the connection.
    Seconds defaultTimeoutDuration() const { return m_defaultTimeoutDuration; }

#if ENABLE(CORE_IPC_SIGNPOSTS)
    static inline bool signpostsEnabled()
    {
        auto state = s_signpostState.load(std::memory_order_relaxed);
        if (state == SignpostState::NotChecked) [[unlikely]] {
            signpostsEnabledSlow();
            state = s_signpostState.load(std::memory_order_relaxed);
        }
        return state == SignpostState::Enabled;
    }
    NODELETE static void forceEnableSignposts();
#endif

private:
    StreamClientConnection(Ref<Connection>, StreamClientConnectionBuffer&&, Seconds defaultTimeoutDuration);

    // MessageReceiveQueue. Receives the builtin MessageName::InitializeStreamClientConnection from
    // the server on the connection receive thread.
    void enqueueMessage(Connection&, UniqueRef<Decoder>&&) final;

    template<typename T>
    bool trySendStream(std::span<uint8_t>, T& message);
    template<typename T>
    bool trySendAsyncWithReplyStream(std::span<uint8_t>, T& message, AsyncReplyID);
    template<typename T>
    std::optional<SendSyncResult<T>> trySendSyncStream(T& message, Timeout, std::span<uint8_t>);
    // The span may end at a server offset that was read some messages ago, so if the message does not fit, reads it
    // again and retries with a larger span before the caller sends out of stream. Updates span to the last one acquired.
    template<typename TrySend>
    auto trySendStreamWithLargerSpanRetry(std::optional<std::span<uint8_t>>& span, NOESCAPE TrySend&& trySend) -> decltype(trySend(*span))
    {
        if (auto result = trySend(*span))
            return result;
        auto largerSpan = m_buffer.acquireLargerNoWait(span->size());
        if (!largerSpan)
            return { };
        span = largerSpan;
        return trySend(*span);
    }
    Error trySendDestinationIDIfNeeded(uint64_t destinationID, Timeout);
    std::optional<std::span<uint8_t>> tryAcquire(Timeout);
    // The error of a failed tryAcquire().
    Error acquireFailureError() const;
    void sendProcessOutOfStreamMessage(std::span<uint8_t>);
    using WakeUpServer = StreamClientConnectionBuffer::WakeUpServer;
    void wakeUpServerBatched(WakeUpServer);
    void wakeUpServer(WakeUpServer);

#if ENABLE(CORE_IPC_SIGNPOSTS)
    enum class SignpostState : uint8_t { NotChecked, Disabled, Enabled };
    static std::atomic<SignpostState> s_signpostState;

    static void signpostsEnabledSlow();
    static uintptr_t generateSignpostIdentifier();
    void emitSendSignpost(MessageName);
#endif

    const Ref<Connection> m_connection;
    class DedicatedConnectionClient final : public Connection::Client {
        WTF_MAKE_TZONE_ALLOCATED(DedicatedConnectionClient);
        WTF_MAKE_NONCOPYABLE(DedicatedConnectionClient);
        WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(DedicatedConnectionClient);
    public:
        DedicatedConnectionClient(StreamClientConnection&, Connection::Client&);

        void ref() const final { m_owner->ref(); }
        void deref() const final { m_owner->deref(); }

        // Connection::Client overrides.
        void didReceiveMessage(Connection&, Decoder&) final;
        void didReceiveSyncMessage(Connection&, Decoder&, UniqueRef<Encoder>&) final;
        void didClose(Connection&) final;
        void didReceiveInvalidMessage(Connection&, MessageName, const Vector<uint32_t>& indicesOfObjectsFailingDecoding) final;
    private:
        const CheckedRef<StreamClientConnection> m_owner;
        WeakPtr<Connection::Client> m_receiver;
    };
    const std::unique_ptr<DedicatedConnectionClient> m_dedicatedConnectionClient;
    uint64_t m_currentDestinationID { 0 };
    StreamClientConnectionBuffer m_buffer;
    unsigned m_maxBatchSize { 100 }; // Number of messages marked as StreamBatched to accumulate before notifying the server.
    unsigned m_batchSize { 0 };
    const Seconds m_defaultTimeoutDuration;
    bool m_hasMessageReceiveQueue { false };

    friend class WebKit::IPCTestingAPI::JSIPCStreamClientConnection;
};

template<typename T, typename U, typename V>
Error StreamClientConnection::send(T&& message, ObjectIdentifierGeneric<U, V> destinationID)
{
#if ENABLE(CORE_IPC_SIGNPOSTS)
    if (signpostsEnabled())
        emitSendSignpost(message.name());
#endif

    static_assert(!T::isSync, "Message is sync!");
    static_assert(!messageIsAsyncWithReply(T::name()), "Message with reply must be sent with sendWithAsyncReply");

    std::optional<std::span<uint8_t>> span;
    if (destinationID.toUInt64() == m_currentDestinationID)
        span = m_buffer.acquireNoWait();

    if (!span) {
        Timeout timeout = defaultTimeout();
        auto error = trySendDestinationIDIfNeeded(destinationID.toUInt64(), timeout);
        if (error != Error::NoError)
            return error;
        span = tryAcquire(timeout);
        if (!span)
            return acquireFailureError();
    }

    if constexpr (T::isStreamEncodable) {
        if (trySendStreamWithLargerSpanRetry(span, [&](auto streamSpan) { return trySendStream(streamSpan, message); }))
            return Error::NoError;
    }
    sendProcessOutOfStreamMessage(WTF::move(*span));
    return m_connection->send(std::forward<T>(message), destinationID, IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply);
}

template<typename T, typename C, typename U, typename V>
std::optional<StreamClientConnection::AsyncReplyID> StreamClientConnection::sendWithAsyncReply(T&& message, C&& completionHandler, ObjectIdentifierGeneric<U, V> destinationID)
{
#if ENABLE(CORE_IPC_SIGNPOSTS)
    uintptr_t signpostIdentifier = 0;
    if (signpostsEnabled()) [[unlikely]] {
        signpostIdentifier = generateSignpostIdentifier();
        WTFBeginSignpost(signpostIdentifier, StreamClientConnection, "sendWithAsyncReply: %" PUBLIC_LOG_STRING, description(message.name()).characters());
    }
#endif

    static_assert(!T::isSync, "Message is sync!");
    static_assert(messageIsAsyncWithReply(T::name()), "Message with reply expected");
    Timeout timeout = defaultTimeout();
    auto error = trySendDestinationIDIfNeeded(destinationID.toUInt64(), timeout);
    if (error != Error::NoError)
        return std::nullopt; // FIXME: Propagate errors.

    auto span = tryAcquire(timeout);
    if (!span)
        return std::nullopt; // FIXME: Propagate errors.

    Ref connection = m_connection;
    auto handler = Connection::makeAsyncReplyHandler<T>(std::forward<C>(completionHandler));
    auto replyID = *handler.replyID;
#if ENABLE(CORE_IPC_SIGNPOSTS)
    if (signpostIdentifier) [[unlikely]] {
        handler.completionHandler = CompletionHandler<void(Connection*, Decoder*)>([signpostIdentifier, handler = WTF::move(handler.completionHandler)](Connection* connection, Decoder* decoder) mutable {
            WTFEndSignpost(signpostIdentifier, StreamClientConnection);
            handler(connection, decoder);
        });
    }
#endif
    connection->addAsyncReplyHandler(WTF::move(handler));

    if constexpr (T::isStreamEncodable) {
        if (trySendStreamWithLargerSpanRetry(span, [&](auto streamSpan) { return trySendAsyncWithReplyStream(streamSpan, message, replyID); }))
            return replyID;
    }

    sendProcessOutOfStreamMessage(WTF::move(*span));
    auto encoder = makeUniqueRef<Encoder>(T::name(), destinationID.toUInt64());
    encoder.get() << replyID;
    message.encode(encoder.get());
    if (connection->sendMessage(WTF::move(encoder), IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply, { }) == Error::NoError)
        return replyID;

    // replyHandlerToCancel might be already cancelled if invalidate() happened in-between.
    if (auto replyHandlerToCancel = connection->takeAsyncReplyHandler(replyID)) {
        // FIXME(https://bugs.webkit.org/show_bug.cgi?id=248947): Current contract is that completionHandler
        // is called on the connection run loop.
        // This does not make sense. However, this needs a change that is done later.
        RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(replyHandlerToCancel)]() mutable {
            completionHandler(nullptr, nullptr);
        });
    }
    return std::nullopt;
}

template<typename T, typename C, typename U, typename V>
std::optional<StreamClientConnection::AsyncReplyID> StreamClientConnection::sendWithAsyncReplyOnDispatcher(T&& message, GuaranteedSerialFunctionDispatcher& dispatcher, C&& completionHandler, ObjectIdentifierGeneric<U, V> destinationID)
{
#if ENABLE(CORE_IPC_SIGNPOSTS)
    uintptr_t signpostIdentifier = 0;
    if (signpostsEnabled()) [[unlikely]] {
        signpostIdentifier = generateSignpostIdentifier();
        WTFBeginSignpost(signpostIdentifier, StreamClientConnection, "sendWithAsyncReply: %" PUBLIC_LOG_STRING, description(message.name()).characters());
    }
#endif

    static_assert(!T::isSync, "Message is sync!");
    static_assert(messageIsAsyncWithReply(T::name()), "Message with reply expected");
    Timeout timeout = defaultTimeout();
    auto error = trySendDestinationIDIfNeeded(destinationID.toUInt64(), timeout);
    if (error != Error::NoError)
        return { }; // FIXME: Propagate errors.

    auto span = tryAcquire(timeout);
    if (!span)
        return { }; // FIXME: Propagate errors.

    Ref connection = m_connection;
    auto handler = Connection::makeAsyncReplyHandlerWithDispatcher<T>(std::forward<C>(completionHandler), dispatcher);
    if (!handler.replyID)
        return { };
    auto replyID = *handler.replyID;
#if ENABLE(CORE_IPC_SIGNPOSTS)
    if (signpostIdentifier) [[unlikely]] {
        handler.completionHandler = CompletionHandler<void(Connection*, std::unique_ptr<Decoder>&&)>([signpostIdentifier, handler = WTF::move(handler.completionHandler)](Connection* connection, std::unique_ptr<Decoder>&& decoder) mutable {
            WTFEndSignpost(signpostIdentifier, StreamClientConnection);
            handler(connection, WTF::move(decoder));
        });
    }
#endif
    connection->addAsyncReplyHandlerWithDispatcher(WTF::move(handler));

    if constexpr(T::isStreamEncodable) {
        if (trySendStreamWithLargerSpanRetry(span, [&](auto streamSpan) { return trySendAsyncWithReplyStream(streamSpan, message, replyID); }))
            return replyID;
    }

    sendProcessOutOfStreamMessage(WTF::move(*span));
    auto encoder = makeUniqueRef<Encoder>(T::name(), destinationID.toUInt64());
    encoder.get() << replyID;
    message.encode(encoder.get());
    if (connection->sendMessage(WTF::move(encoder), IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply, { }) == Error::NoError)
        return replyID;

    // replyHandlerToCancel might be already cancelled if invalidate() happened in-between.
    if (auto replyHandlerToCancel = connection->takeAsyncReplyHandlerWithDispatcher(replyID)) {
        dispatcher.dispatch([completionHandler = WTF::move(replyHandlerToCancel)]() mutable {
            completionHandler(nullptr, nullptr);
        });
    }
    return { };
}

template<typename T>
bool StreamClientConnection::trySendStream(std::span<uint8_t> span, T& message)
{
    StreamConnectionEncoder messageEncoder { T::name(), span };
    message.encode(messageEncoder);
    if (messageEncoder) {
        auto wakeUpResult = m_buffer.release(messageEncoder.size());
        if constexpr (T::isStreamBatched)
            wakeUpServerBatched(wakeUpResult);
        else
            wakeUpServer(wakeUpResult);
        return true;
    }
    return false;
}

template<typename T>
bool StreamClientConnection::trySendAsyncWithReplyStream(std::span<uint8_t> span, T& message, AsyncReplyID replyID)
{
    StreamConnectionEncoder messageEncoder { T::name(), span };
    // Encode the reply ID as a header field (right after the message name) so the receiver can
    // recover it without decoding the message arguments (see Decoder and messageIsAsyncWithReply).
    messageEncoder << replyID;
    message.encode(messageEncoder);
    if (messageEncoder) {
        auto wakeUpResult = m_buffer.release(messageEncoder.size());
        if constexpr (T::isStreamBatched)
            wakeUpServerBatched(wakeUpResult);
        else
            wakeUpServer(wakeUpResult);
        return true;
    }
    return false;
}

template<typename T, typename U, typename V>
StreamClientConnection::SendSyncResult<T> StreamClientConnection::sendSync(T&& message, ObjectIdentifierGeneric<U, V> destinationID)
{
#if ENABLE(CORE_IPC_SIGNPOSTS)
    uintptr_t signpostIdentifier = 0;
    if (signpostsEnabled()) [[unlikely]] {
        signpostIdentifier = generateSignpostIdentifier();
        WTFBeginSignpost(signpostIdentifier, StreamClientConnection, "sendSync: %" PUBLIC_LOG_STRING, description(message.name()).characters());
    }
    auto endSignpost = makeScopeExit([signpostIdentifier] {
        if (signpostIdentifier) [[unlikely]]
            WTFEndSignpost(signpostIdentifier, StreamClientConnection);
    });
#endif

    static_assert(T::isSync, "Message is not sync!");
    Timeout timeout = defaultTimeout();
    auto error = trySendDestinationIDIfNeeded(destinationID.toUInt64(), timeout);
    if (error != Error::NoError)
        return { error };

    auto span = tryAcquire(timeout);
    if (!span)
        return { acquireFailureError() };

    if constexpr (T::isStreamEncodable) {
        if (auto sendResult = trySendStreamWithLargerSpanRetry(span, [&](auto streamSpan) { return trySendSyncStream(message, timeout, streamSpan); }))
            return WTF::move(*sendResult);
    }
    sendProcessOutOfStreamMessage(WTF::move(*span));
    return m_connection->sendSync(std::forward<T>(message), destinationID.toUInt64(), timeout);
}

template<typename T, typename U, typename V>
Error StreamClientConnection::waitForAndDispatchImmediately(ObjectIdentifierGeneric<U, V> destinationID, OptionSet<WaitForOption> waitForOptions)
{
    Timeout timeout = defaultTimeout();
    return m_connection->waitForAndDispatchImmediately<T>(destinationID, timeout, waitForOptions);
}

template<typename T>
Error StreamClientConnection::waitForAsyncReplyAndDispatchImmediately(AsyncReplyID replyID)
{
    Timeout timeout = defaultTimeout();
    return m_connection->waitForAsyncReplyAndDispatchImmediately<T>(replyID, timeout);
}

template<typename T>
std::optional<StreamClientConnection::SendSyncResult<T>> StreamClientConnection::trySendSyncStream(T& message, Timeout timeout, std::span<uint8_t> span)
{
    // In this function, SendSyncResult<T> { } means error happened and caller should stop processing.
    // std::nullopt means we couldn't send through the stream, so try sending out of stream.
    auto syncRequestID = m_connection->makeSyncRequestID();
    if (!m_connection->pushPendingSyncRequestID(syncRequestID))
        return { { Error::CantWaitForSyncReplies } };

    auto decoderResult = [&] -> std::optional<Connection::DecoderOrError> {
        StreamConnectionEncoder messageEncoder { T::name(), span };
        messageEncoder << syncRequestID;
        message.encode(messageEncoder);
        if (!messageEncoder)
            return std::nullopt;

        auto wakeUpResult = m_buffer.release(messageEncoder.size());
        wakeUpServer(wakeUpResult);
        if constexpr (T::isReplyStreamEncodable) {
            auto replySpan = m_buffer.tryAcquireAll(timeout);
            if (!replySpan)
                return makeUnexpected(Error::FailedToAcquireReplyBufferSpan);

            auto decoder = makeUniqueRef<Decoder>(*replySpan, m_currentDestinationID);
            if (decoder->messageName() != MessageName::ProcessOutOfStreamMessage) {
                ASSERT(decoder->messageName() == MessageName::SyncMessageReply || decoder->messageName() == MessageName::CancelSyncMessageReply);
                return decoder;
            }
        } else
            m_buffer.resetClientOffset();

        return m_connection->waitForSyncReply(syncRequestID, T::name(), timeout, { });
    }();
    m_connection->popPendingSyncRequestID(syncRequestID);

    if (!decoderResult)
        return std::nullopt;

    if (!decoderResult->has_value())
        return { decoderResult->error() };
    UniqueRef decoder = WTF::move(decoderResult->value());
    if (decoder->messageName() == MessageName::CancelSyncMessageReply)
        return { Error::SyncMessageCancelled };
    std::optional<typename T::ReplyArguments> replyArguments;
    decoder.get() >> replyArguments;
    if (!replyArguments)
        return { Error::FailedToDecodeReplyArguments };
    return { { WTF::move(decoder), WTF::move(*replyArguments) } };
}

inline Error StreamClientConnection::trySendDestinationIDIfNeeded(uint64_t destinationID, Timeout timeout)
{
    if (destinationID == m_currentDestinationID)
        return Error::NoError;

    auto span = tryAcquire(timeout);
    if (!span)
        return acquireFailureError();

    StreamConnectionEncoder encoder { MessageName::SetStreamDestinationID, *span };
    if (!(encoder << destinationID)) {
        ASSERT_NOT_REACHED(); // Size of the minimum allocation is incorrect. Likely an alignment issue.
        return Error::StreamConnectionEncodingError;
    }
    auto wakeUpResult = m_buffer.release(encoder.size());
    wakeUpServerBatched(wakeUpResult);
    m_currentDestinationID = destinationID;
    return Error::NoError;
}

inline std::optional<std::span<uint8_t>> StreamClientConnection::tryAcquire(Timeout timeout)
{
    if (auto span = m_buffer.acquireNoWait())
        return span;
    // The buffer is full. A closed connection has no server to free space, so do not wait for it. This is
    // checked only here, as most messages find buffer space and need not pay for the check.
    if (!m_connection->isValid()) [[unlikely]]
        return std::nullopt;
    // If a batch is pending, the server may be asleep and nothing else will wake it, so it would
    // never free the space waited for below. Flush the batch first. This does nothing if no batch is pending.
    flushBatch();
    return m_buffer.tryAcquire(timeout);
}

inline Error StreamClientConnection::acquireFailureError() const
{
    return m_connection->isValid() ? Error::FailedToAcquireBufferSpan : Error::InvalidConnection;
}

inline void StreamClientConnection::sendProcessOutOfStreamMessage(std::span<uint8_t> span)
{
    StreamConnectionEncoder encoder { MessageName::ProcessOutOfStreamMessage, span };
    // Not notifying on wake up since the out-of-stream message will do that.
    auto result = m_buffer.release(encoder.size());
    UNUSED_VARIABLE(result);
    m_batchSize = 0;
}

}
