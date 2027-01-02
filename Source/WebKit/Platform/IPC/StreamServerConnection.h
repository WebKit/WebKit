/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#include "Connection.h"
#include "Decoder.h"
#include "Encoder.h"
#include "IPCEvent.h"
#include "MessageNames.h"
#include "StreamMessageReceiver.h"
#include "StreamServerConnectionBuffer.h"
#include "WebKitSharedExportMacros.h"
#include <wtf/Deque.h>
#include <wtf/Lock.h>
#include <wtf/SwiftBridging.h>

namespace IPC {

class StreamConnectionWorkQueue;

struct StreamServerConnectionHandle {
    WTF_MAKE_NONCOPYABLE(StreamServerConnectionHandle);
    StreamServerConnectionHandle(Connection::Handle&& connection, StreamConnectionBuffer::Handle&& bufferHandle, Signal&& clientWaitSignal)
        : outOfStreamConnection(WTF::move(connection))
        , buffer(WTF::move(bufferHandle))
        , clientWaitSignal(WTF::move(clientWaitSignal))
    { }
    StreamServerConnectionHandle(StreamServerConnectionHandle&&) = default;
    StreamServerConnectionHandle& operator=(StreamServerConnectionHandle&&) = default;

    Connection::Handle outOfStreamConnection;
    StreamConnectionBuffer::Handle buffer;
    // Signals the client's clientWait Event to release it from ring buffer backpressure. The client
    // creates the pair so that the wait is interrupted if this process dies and no senders remain.
    Signal clientWaitSignal;
};

struct StreamServerConnectionParameters {
#if ENABLE(IPC_TESTING_API)
    bool ignoreInvalidMessageForTesting { false };
#endif
};

class StreamServerConnectionClient : public StreamMessageReceiver, public CanMakeThreadSafeCheckedPtr<StreamServerConnectionClient> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(StreamServerConnectionClient);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(StreamServerConnectionClient);
public:
    virtual void didReceiveInvalidMessage(StreamServerConnection&, MessageName, const Vector<uint32_t>& indicesOfObjectsFailingDecoding) = 0;
    virtual void didRunOutOfMessages() { }

protected:
    virtual ~StreamServerConnectionClient() = default;
};

// StreamServerConnection represents the connection between stream client and server, as used by the server.
//
// StreamServerConnection:
//  * Holds the messages towards the server.
//  * Sends the replies back to the client via the stream or normal Connection fallback.
//
// Receiver template contract:
//   void didReceiveStreamMessage(StreamServerConnection&, Decoder&);
//
// The StreamServerConnection does not trust the StreamClientConnection.
class WEBKIT_SHARED_EXPORT StreamServerConnection final : public ThreadSafeRefCounted<StreamServerConnection>, private MessageReceiveQueue, private Connection::Client {
    WTF_MAKE_NONCOPYABLE(StreamServerConnection);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(StreamServerConnection);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(StreamServerConnection);
public:
    using AsyncReplyID = Connection::AsyncReplyID;
    using Handle = StreamServerConnectionHandle;
    using Client = StreamServerConnectionClient;

    static RefPtr<StreamServerConnection> tryCreate(Handle&&, const StreamServerConnectionParameters&);
    ~StreamServerConnection() final;

    // Out of line, as InstallAPI expects an exported class's thunks to be exported.
    void ref() const final;
    void deref() const final;

    void startReceivingMessages(StreamMessageReceiver&, ReceiverName, uint64_t destinationID);
    // Stops the message receipt. Note: already received messages might still be delivered.
    void stopReceivingMessages(ReceiverName, uint64_t destinationID);
    // For identifiers chosen by the other process: return false instead of asserting when the identifier is
    // already in use (start), or not in use (stop).
    bool tryStartReceivingMessages(StreamMessageReceiver&, ReceiverName, uint64_t destinationID);
    bool tryStopReceivingMessages(ReceiverName, uint64_t destinationID);

    Connection& connection() LIFETIME_BOUND { return m_connection; }

    enum DispatchResult : bool {
        HasNoMessages,
        HasMoreMessages
    };
    DispatchResult dispatchStreamMessages(size_t messageLimit);
    NODELETE void markCurrentlyDispatchedMessageAsInvalid(ASCIILiteral error);
    NODELETE void markCurrentlyDispatchedMessageAsInvalid(const String&);

    // Called from a stream message handler. True if the handler can defer the message, i.e. the message is
    // an asynchronous message without a reply or attachments.
    bool canCurrentlyDispatchedMessageWait() const { return m_canCurrentlyDispatchedMessageWait; }
    // Called from a stream message handler that cannot handle the message yet, for example because it waits
    // for an object that another connection produces. The message stays in the stream and holds back the
    // messages after it. The work queue dispatches it again when woken up, so the handler must arrange that,
    // and must not have done anything with the message. Only when canCurrentlyDispatchedMessageWait().
    void markCurrentlyDispatchedMessageAsDeferred();
    // For a receiver that encodes its replies itself. All four are called on the work queue.
    //
    // A synchronous message that arrived in the stream, and whose reply is stream encodable, is answered before
    // its dispatch returns: the client reads the reply from the stream buffer as soon as the dispatch releases it.
    // Writes the reply's name and returns the stream buffer after it, for the receiver to encode the reply's
    // arguments in, aligned by address as StreamConnectionEncoder aligns them. Needed for a reply without
    // arguments too. The span is valid until the dispatch returns and is write-only: the sender can write to
    // this memory. The reply overwrites the message, so the receiver has decoded all of it first.
    // Returns nullopt when no synchronous message from the stream is being dispatched. For a message that arrived
    // out of the stream, sendSyncReplyOutOfStream() alone sends the reply.
    std::optional<std::span<uint8_t>> beginSyncReplyInStream() LIFETIME_BOUND;
    // The reply did not fit: tells the client to wait for it out of the stream. The receiver then sends it with
    // sendSyncReplyOutOfStream(), during the dispatch or later; until then the client waits. After it,
    // beginSyncReplyInStream() returns nullopt.
    void abandonSyncReplyInStream();
    // Sends a reply, encoded as a SyncMessageReply with the message's sync request ID, out of the stream. The only
    // call needed when the message's reply is not stream encodable.
    void sendSyncReplyOutOfStream(UniqueRef<Encoder>&&);
    // Reports an invalid message once its dispatch has returned; during a dispatch, use
    // markCurrentlyDispatchedMessageAsInvalid(). Returns false if the connection is not open, as when it is
    // already invalidated: no one is left to tell, so the caller reports the sender another way. Does nothing and
    // returns true while invalid messages are ignored for testing: the receiver then cancels any reply itself.
    [[nodiscard]] bool didReceiveInvalidMessageAfterDispatch(MessageName);
    // The work queue that dispatches the messages of this connection. Null until open().
    StreamConnectionWorkQueue* workQueue() const LIFETIME_BOUND { return m_workQueue.get(); }

    void open(Client&, StreamConnectionWorkQueue&);
    void invalidate();
    template<typename T> Error send(T&& message, const ObjectIdentifierGenericBase& destinationID);

    template<typename T, typename... Arguments>
    void sendSyncReply(Connection::SyncRequestID, Arguments&&...);

#if ENABLE(IPC_TESTING_API)
    void setIgnoreInvalidMessageForTesting() { m_connection->setIgnoreInvalidMessageForTesting(); }
    bool ignoreInvalidMessageForTesting() const { return m_connection->ignoreInvalidMessageForTesting(); }
#endif

    template<typename T, typename... Arguments>
    void sendAsyncReply(AsyncReplyID, Arguments&&...);

private:
    StreamServerConnection(Ref<Connection>, StreamServerConnectionBuffer&&, Signal&& clientWaitSignal);

    // MessageReceiveQueue
    void enqueueMessage(Connection&, UniqueRef<Decoder>&&) final;

    // Connection::Client
    void didReceiveMessage(Connection&, Decoder&) final;
    void didReceiveSyncMessage(Connection&, Decoder&, UniqueRef<Encoder>&) final;
    void didClose(Connection&) final;
    void didReceiveInvalidMessage(Connection&, MessageName, const Vector<uint32_t>& indicesOfObjectsFailingDecoding) final;

    bool processSetStreamDestinationID(Decoder&, RefPtr<StreamMessageReceiver>& currentReceiver);
    enum class ProcessResult : uint8_t { Processed, Deferred, Invalid };
    ProcessResult processStreamMessage(Decoder&, StreamMessageReceiver&);
    ProcessResult processOutOfStreamMessage(Decoder&);
    ProcessResult dispatchDeferrableStreamMessage(Decoder&, StreamMessageReceiver&);
    bool dispatchStreamMessage(Decoder&, StreamMessageReceiver&);
    void dispatchDidReceiveInvalidMessage(Decoder&);
    // If an async-reply message was not handled (no receiver, or the receiver did not take ownership
    // of the reply handler), tell the sender to cancel its pending reply handler over the underlying
    // connection so it is not orphaned.
    void sendAsyncReplyCancelIfNeeded(const Decoder&);

    using WakeUpClient = StreamServerConnectionBuffer::WakeUpClient;
    const Ref<IPC::Connection> m_connection;
    RefPtr<StreamConnectionWorkQueue> m_workQueue;
    CheckedPtr<Client> m_client;
    StreamServerConnectionBuffer m_buffer;

    Lock m_outOfStreamMessagesLock;
    Deque<UniqueRef<Decoder>> m_outOfStreamMessages WTF_GUARDED_BY_LOCK(m_outOfStreamMessagesLock);

    std::unique_ptr<IPC::Encoder> m_syncReplyToDispatch;
    Lock m_receiversLock;
    using ReceiversMap = HashMap<std::pair<uint8_t, uint64_t>, Ref<StreamMessageReceiver>>;
    ReceiversMap m_receivers WTF_GUARDED_BY_LOCK(m_receiversLock);
    uint64_t m_currentDestinationID { 0 };
    // Signalled to release the client from ring buffer backpressure.
    Signal m_clientWaitSignal;
    bool m_isProcessingStreamMessage { false };
    bool m_canReplyInStream { false };
    bool m_canCurrentlyDispatchedMessageWait { false };
    bool m_isCurrentlyDispatchedMessageDeferred { false };
    bool m_didReceiveInvalidMessage { false };
#if ASSERT_ENABLED
    bool m_isDispatchingMessage { false };
#endif
    friend class StreamConnectionWorkQueue;
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refStreamServerConnection, derefStreamServerConnection);

template<typename T>
Error StreamServerConnection::send(T&& message, const ObjectIdentifierGenericBase& destinationID)
{
    return m_connection->send(std::forward<T>(message), destinationID);
}

template<typename T, typename... Arguments>
void StreamServerConnection::sendSyncReply(Connection::SyncRequestID syncRequestID, Arguments&&... arguments)
{
    if constexpr(T::isReplyStreamEncodable) {
        if (m_isProcessingStreamMessage) {
            auto span = m_buffer.acquireAll();
            {
                StreamConnectionEncoder messageEncoder { MessageName::SyncMessageReply, span };
                ((messageEncoder << arguments), ...);
                if (messageEncoder)
                    return;
            }
            StreamConnectionEncoder outOfStreamEncoder { MessageName::ProcessOutOfStreamMessage, span };
        }
    }
    auto encoder = makeUniqueRef<Encoder>(MessageName::SyncMessageReply, syncRequestID.toUInt64());
    (encoder.get() << ... << std::forward<Arguments>(arguments));
    sendSyncReplyOutOfStream(WTF::move(encoder));
}

template<typename T, typename... Arguments>
void StreamServerConnection::sendAsyncReply(AsyncReplyID asyncReplyID, Arguments&&... arguments)
{
    m_connection->sendAsyncReply<T>(asyncReplyID, std::forward<Arguments>(arguments)...);
}

inline void markCurrentlyDispatchedMessageAsInvalid(StreamServerConnection& connection, ASCIILiteral error)
{
    connection.markCurrentlyDispatchedMessageAsInvalid(error);
}

inline void markCurrentlyDispatchedMessageAsInvalid(const RefPtr<StreamServerConnection>& connection, ASCIILiteral error)
{
    if (connection)
        connection->markCurrentlyDispatchedMessageAsInvalid(error);
}

}

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refStreamServerConnection(IPC::StreamServerConnection* obj)
{
    obj->ref();
}

inline void derefStreamServerConnection(IPC::StreamServerConnection* obj)
{
    obj->deref();
}
#endif
