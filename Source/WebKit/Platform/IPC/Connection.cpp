/*
 * Copyright (C) 2010-2016 Apple Inc. All rights reserved.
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

#include "config.h"
#include "Connection.h"

#include "Encoder.h"
#include "GeneratedSerializers.h"
#include "Logging.h"
#include "MessageFlags.h"
#include "MessageLog.h"
#include "MessageReceiveQueues.h"
#include "WorkQueueMessageReceiver.h"
#include <memory>
#include <wtf/ArgumentCoder.h>
#include <wtf/Borrow.h>
#include <wtf/HashCountedSet.h>
#include <wtf/HashSet.h>
#include <wtf/Lock.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/ObjectIdentifier.h>
#include <wtf/RunLoop.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/Scope.h>
#include <wtf/SetForScope.h>
#include <wtf/SystemTracing.h>
#include <wtf/Threading.h>
#include <wtf/WTFProcess.h>
#include <wtf/text/WTFString.h>
#include <wtf/threads/BinarySemaphore.h>

#if PLATFORM(COCOA)
#include "MachMessage.h"
#include <CoreFoundation/CoreFoundation.h>
#endif

#if USE(UNIX_DOMAIN_SOCKETS)
#include "ArgumentCodersUnix.h"
#include "UnixMessage.h"
#endif

namespace IPC {

#if PLATFORM(COCOA)
// The IPC connection gets killed if the incoming message queue reaches 50000 messages before the main thread has a chance to dispatch them.
constexpr size_t maxPendingIncomingMessagesKillingThreshold { 50000 };
#endif

constexpr Seconds largeOutgoingMessageQueueTimeThreshold { 20_s };

std::atomic<unsigned> UnboundedSynchronousIPCScope::unboundedSynchronousIPCCount = 0;

thread_local Connection::MessageDispatchScope* Connection::MessageDispatchScope::s_current { nullptr };

#if ENABLE(UNFAIR_LOCK)
static UnfairLock s_connectionMapLock;
#else
static Lock s_connectionMapLock;
#endif

class Connection::DeferredMainRunLoopDispatcher final : public FunctionDispatcher {
public:
    ~DeferredMainRunLoopDispatcher()
    {
        for (auto& function : borrow(m_functions))
            RunLoop::mainSingleton().dispatch(WTF::move(function));
    }

    void dispatch(Function<void()>&& function) final { m_functions.append(WTF::move(function)); }

private:
    Vector<Function<void()>, 1> m_functions;
};

class Connection::SyncMessageState final : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<SyncMessageState> {
public:
    static Ref<SyncMessageState> getOrCreate(SerialFunctionDispatcher&);
    Ref<SerialFunctionDispatcher> dispatcher() const { return m_dispatcher; }
    ~SyncMessageState();

    void wakeUpClientRunLoop()
    {
        m_waitForSyncReplySemaphore.signal();
    }

    bool wait(Timeout timeout)
    {
        return m_waitForSyncReplySemaphore.waitUntil(timeout.deadline());
    }

    // Returns true if this message will be handled on a client thread that is currently
    // waiting for a reply to a synchronous message.
    bool processIncomingMessage(Connection& connectionForLockCheck, UniqueRef<Decoder>&) WTF_REQUIRES_LOCK(connectionForLockCheck.m_incomingMessagesLock);

    // Dispatch pending messages that should be dispatched while waiting for a sync reply.
    void dispatchMessages();

    // Dispatch pending messages that should be dispatched while waiting for a sync reply,
    // up until the message with the provided identifier.
    void dispatchMessagesUntil(MessageIdentifier lastMessageToDispatch);

    // Dispatch pending messages that should be dispatched while waiting for a sync reply,
    // and were queued before the provided identifier was generated.
    void dispatchMessagesQueuedBefore(MessageIdentifier);

    // Add matching pending messages to the provided MessageReceiveQueue.
    void enqueueMatchingMessages(Connection&, MessageReceiveQueue&, const ReceiverMatcher&);

    // Dispatch pending sync messages for given connection.
    void dispatchMessagesAndResetDidScheduleDispatchMessagesForConnection(Connection&);

    std::optional<MessageIdentifier> identifierOfLastMessageToDispatchWhileWaitingForSyncReply();

private:
    explicit SyncMessageState(SerialFunctionDispatcher& dispatcher)
        : m_dispatcher(dispatcher)
    {
    }
    static Lock syncMessageStateMapLock;
    NODELETE static HashMap<Ref<SerialFunctionDispatcher>, ThreadSafeWeakPtr<SyncMessageState>>& syncMessageStateMap() WTF_REQUIRES_LOCK(syncMessageStateMapLock)
    {
        static NeverDestroyed<HashMap<Ref<SerialFunctionDispatcher>, ThreadSafeWeakPtr<SyncMessageState>>> map;
        return map;
    }

    BinarySemaphore m_waitForSyncReplySemaphore;

    // Protects m_didScheduleDispatchMessagesWorkSet and m_messagesToDispatchWhileWaitingForSyncReply.
    Lock m_lock;

    // The set of connections for which we've scheduled a call to dispatchMessageAndResetDidScheduleDispatchMessagesForConnection.
    HashSet<Ref<Connection>> m_didScheduleDispatchMessagesWorkSet WTF_GUARDED_BY_LOCK(m_lock);
    HashSet<Ref<Connection>> m_allMessagesShouldBeDispatchedWhileWaitingForSyncReplySet WTF_GUARDED_BY_LOCK(m_lock);

    struct ConnectionAndIncomingMessage {
        Ref<Connection> connection;
        UniqueRef<Decoder> message;
        MessageIdentifier identifier { MessageIdentifier::generate() };

        void dispatch()
        {
            Ref { connection }->dispatchMessage(WTF::move(message), identifier);
        }
    };
    Deque<ConnectionAndIncomingMessage> m_messagesBeingDispatched WTF_GUARDED_BY_CAPABILITY(m_dispatcher.get());
    Deque<ConnectionAndIncomingMessage> m_messagesToDispatchWhileWaitingForSyncReply WTF_GUARDED_BY_LOCK(m_lock);

    const Ref<SerialFunctionDispatcher> m_dispatcher;
};

Lock Connection::SyncMessageState::syncMessageStateMapLock;

Ref<Connection::SyncMessageState> Connection::SyncMessageState::getOrCreate(SerialFunctionDispatcher& dispatcher)
{
    Locker locker { syncMessageStateMapLock };
    RefPtr<SyncMessageState> newState;
    return syncMessageStateMap().ensure(dispatcher, [&] {
        newState = adoptRef(*new SyncMessageState(dispatcher));
        return ThreadSafeWeakPtr<SyncMessageState> { newState };
    }).iterator->value.get().releaseNonNull();
}

Connection::SyncMessageState::~SyncMessageState()
{
    Ref dispatcher = this->dispatcher();

    Locker locker { syncMessageStateMapLock };
    syncMessageStateMap().remove(dispatcher);
}

void Connection::SyncMessageState::enqueueMatchingMessages(Connection& connection, MessageReceiveQueue& receiveQueue, const ReceiverMatcher& receiverMatcher)
{
    assertIsCurrent(m_dispatcher.get());
    auto enqueueMatchingMessagesInContainer = [&](Deque<ConnectionAndIncomingMessage>& connectionAndMessages) {
        Deque<ConnectionAndIncomingMessage> rest;
        for (auto& connectionAndMessage : connectionAndMessages) {
            if (connectionAndMessage.connection.ptr() == &connection && connectionAndMessage.message->matches(receiverMatcher))
                receiveQueue.enqueueMessage(connection, WTF::move(connectionAndMessage.message));
            else
                rest.append(WTF::move(connectionAndMessage));
        }
        connectionAndMessages = WTF::move(rest);
    };
    Locker locker { m_lock };
    enqueueMatchingMessagesInContainer(m_messagesBeingDispatched);
    enqueueMatchingMessagesInContainer(m_messagesToDispatchWhileWaitingForSyncReply);
}

bool Connection::SyncMessageState::processIncomingMessage(Connection& connection, UniqueRef<Decoder>& message)
{
    bool shouldDispatch;
    {
        Locker locker { m_lock };
        if (!m_allMessagesShouldBeDispatchedWhileWaitingForSyncReplySet.contains(&connection)) {
            switch (message->shouldDispatchMessageWhenWaitingForSyncReply()) {
            case ShouldDispatchWhenWaitingForSyncReply::No:
                return false;
            case ShouldDispatchWhenWaitingForSyncReply::YesDuringUnboundedIPC:
                if (!UnboundedSynchronousIPCScope::hasOngoingUnboundedSyncIPC())
                    return false;
                break;
            case ShouldDispatchWhenWaitingForSyncReply::Yes:
                break;
            }
        }

        shouldDispatch = m_didScheduleDispatchMessagesWorkSet.add(connection).isNewEntry;
        connection.m_incomingMessagesLock.assertIsOwner();
        if (message->shouldMaintainOrderingWithAsyncMessages()) {
            m_allMessagesShouldBeDispatchedWhileWaitingForSyncReplySet.add(connection);
            // This sync message should maintain ordering with async messages so we need to process the pending async messages first.
            while (!connection.m_incomingMessages.isEmpty())
                m_messagesToDispatchWhileWaitingForSyncReply.append(ConnectionAndIncomingMessage { connection, connection.m_incomingMessages.takeFirst() });
        }
        m_messagesToDispatchWhileWaitingForSyncReply.append(ConnectionAndIncomingMessage { connection, WTF::move(message) });
    }

    if (shouldDispatch) {
        connection.dispatchIncomingMessageWork([protectedConnection = Ref { connection }] mutable {
            protectedConnection->dispatchSyncStateMessages();
        });
    }

    // Signal here rather than after the caller releases connection.m_incomingMessagesLock, since the caller has to drop
    // its reference to this SyncMessageState while still holding that lock (see Connection::processIncomingMessage()).
    wakeUpClientRunLoop();

    return true;
}

void Connection::SyncMessageState::dispatchMessages()
{
    assertIsCurrent(m_dispatcher.get());
    {
        Locker locker { m_lock };
        if (m_messagesBeingDispatched.isEmpty())
            m_messagesBeingDispatched = std::exchange(m_messagesToDispatchWhileWaitingForSyncReply, { });
        else {
            while (!m_messagesToDispatchWhileWaitingForSyncReply.isEmpty())
                m_messagesBeingDispatched.append(m_messagesToDispatchWhileWaitingForSyncReply.takeFirst());
        }
    }

    while (!m_messagesBeingDispatched.isEmpty())
        m_messagesBeingDispatched.takeFirst().dispatch();
}

void Connection::SyncMessageState::dispatchMessagesUntil(MessageIdentifier lastMessageToDispatch)
{
    assertIsCurrent(m_dispatcher.get());
    {
        Locker locker { m_lock };
        if (!m_messagesToDispatchWhileWaitingForSyncReply.containsIf([&](auto& message) { return message.identifier == lastMessageToDispatch; }))
            return; // This message has already been dispatched.

        while (!m_messagesToDispatchWhileWaitingForSyncReply.isEmpty()) {
            m_messagesBeingDispatched.append(m_messagesToDispatchWhileWaitingForSyncReply.takeFirst());
            if (m_messagesBeingDispatched.last().identifier == lastMessageToDispatch)
                break;
        }
    }

    while (!m_messagesBeingDispatched.isEmpty())
        m_messagesBeingDispatched.takeFirst().dispatch();
}

void Connection::SyncMessageState::dispatchMessagesQueuedBefore(MessageIdentifier identifier)
{
    assertIsCurrent(m_dispatcher.get());
    {
        Locker locker { m_lock };
        while (!m_messagesToDispatchWhileWaitingForSyncReply.isEmpty() && m_messagesToDispatchWhileWaitingForSyncReply.first().identifier < identifier)
            m_messagesBeingDispatched.append(m_messagesToDispatchWhileWaitingForSyncReply.takeFirst());
    }

    while (!m_messagesBeingDispatched.isEmpty())
        m_messagesBeingDispatched.takeFirst().dispatch();
}

auto Connection::SyncMessageState::identifierOfLastMessageToDispatchWhileWaitingForSyncReply() -> std::optional<MessageIdentifier>
{
    Locker locker { m_lock };
    if (m_messagesToDispatchWhileWaitingForSyncReply.isEmpty())
        return std::nullopt;
    return m_messagesToDispatchWhileWaitingForSyncReply.last().identifier;
}

void Connection::SyncMessageState::dispatchMessagesAndResetDidScheduleDispatchMessagesForConnection(Connection& connection)
{
    assertIsCurrent(m_dispatcher.get());
    {
        Locker locker { m_lock };
        ASSERT(m_didScheduleDispatchMessagesWorkSet.contains(&connection));
        m_didScheduleDispatchMessagesWorkSet.remove(&connection);
        m_allMessagesShouldBeDispatchedWhileWaitingForSyncReplySet.remove(&connection);
        Deque<ConnectionAndIncomingMessage> messagesToPutBack;
        for (auto& connectionAndIncomingMessage : m_messagesToDispatchWhileWaitingForSyncReply) {
            if (&connection == connectionAndIncomingMessage.connection.ptr())
                m_messagesBeingDispatched.append(WTF::move(connectionAndIncomingMessage));
            else
                messagesToPutBack.append(WTF::move(connectionAndIncomingMessage));
        }
        m_messagesToDispatchWhileWaitingForSyncReply = WTF::move(messagesToPutBack);
    }

    while (!m_messagesBeingDispatched.isEmpty())
        m_messagesBeingDispatched.takeFirst().dispatch(); // This may cause the function to re-enter when there is a nested run loop.
}

Connection::PendingSyncReply::PendingSyncReply() = default;

Connection::PendingSyncReply::PendingSyncReply(Connection::SyncRequestID syncRequestID)
    : syncRequestID(syncRequestID)
{
}

Connection::PendingSyncReply::PendingSyncReply(PendingSyncReply&&) = default;

Connection::PendingSyncReply::~PendingSyncReply() = default;

Ref<Connection> Connection::createServerConnection(Identifier&& identifier, Thread::QOS receiveQueueQOS)
{
    return adoptRef(*new Connection(WTF::move(identifier), true, receiveQueueQOS));
}

Ref<Connection> Connection::createClientConnection(Identifier&& identifier, Thread::QOS receiveQueueQOS)
{
    return adoptRef(*new Connection(WTF::move(identifier), false, receiveQueueQOS));
}

NODELETE static HashMap<IPC::Connection::UniqueID, ThreadSafeWeakPtr<Connection>>& connectionMap() WTF_REQUIRES_LOCK(s_connectionMapLock)
{
    static NeverDestroyed<HashMap<IPC::Connection::UniqueID, ThreadSafeWeakPtr<Connection>>> map;
    return map;
}

Connection::Connection(Identifier&& identifier, bool isServer, Thread::QOS receiveQueueQOS)
    : m_uniqueID(UniqueID::generate())
    , m_isServer(isServer)
    , m_connectionQueue(WorkQueue::create("com.apple.IPC.ReceiveQueue"_s, receiveQueueQOS))
    , m_connectionQueueQOS(receiveQueueQOS)
{
    {
        Locker locker { s_connectionMapLock };
        connectionMap().add(m_uniqueID, this);
    }

    platformInitialize(WTF::move(identifier));
}

Connection::~Connection()
{
    ASSERT(!isValid());

    {
        Locker locker { s_connectionMapLock };
        connectionMap().remove(m_uniqueID);
    }

    cancelAsyncReplyHandlers();
}

RefPtr<Connection> Connection::connection(UniqueID uniqueID)
{
    // FIXME(https://bugs.webkit.org/show_bug.cgi?id=238493): Removing with lock in destructor is not thread-safe.
    Locker locker { s_connectionMapLock };
    return connectionMap().get(uniqueID).get();
}

void Connection::setOnlySendMessagesAsDispatchWhenWaitingForSyncReplyWhenProcessingSuchAMessage(bool flag)
{
    ASSERT(!m_isConnected);

    m_onlySendMessagesAsDispatchWhenWaitingForSyncReplyWhenProcessingSuchAMessage = flag;
}

void Connection::setShouldExitOnSyncMessageSendFailure(bool shouldExitOnSyncMessageSendFailure)
{
    ASSERT(!m_isConnected);

    m_shouldExitOnSyncMessageSendFailure = shouldExitOnSyncMessageSendFailure;
}

// Enqueue any pending message to the MessageReceiveQueue that is meant to go on that queue. This is important to maintain the ordering of
// IPC messages as some messages may get received on the IPC thread before the message receiver registered itself on the main thread.
void Connection::enqueueMatchingMessagesToMessageReceiveQueue(MessageReceiveQueue& receiveQueue, const ReceiverMatcher& receiverMatcher)
{
    if (!isValid())
        return;
    // FIXME: m_isValid starts as true. It will be switched to start as false and toggled as true on
    // open. For the time being, check for m_syncState.
    if (RefPtr syncState = m_syncState)
        syncState->enqueueMatchingMessages(*this, receiveQueue, receiverMatcher);

    Deque<UniqueRef<Decoder>> remainingIncomingMessages;
    for (auto& message : m_incomingMessages) {
        if (message->matches(receiverMatcher))
            receiveQueue.enqueueMessage(*this, WTF::move(message));
        else
            remainingIncomingMessages.append(WTF::move(message));
    }
    m_incomingMessages = WTF::move(remainingIncomingMessages);
}

void Connection::addMessageReceiveQueue(MessageReceiveQueue& receiveQueue, const ReceiverMatcher& receiverMatcher)
{
    Locker incomingMessagesLocker { m_incomingMessagesLock };
    enqueueMatchingMessagesToMessageReceiveQueue(receiveQueue, receiverMatcher);
    m_receiveQueues.add(receiveQueue, receiverMatcher);
}

void Connection::removeMessageReceiveQueue(const ReceiverMatcher& receiverMatcher)
{
    Locker locker { m_incomingMessagesLock };
    m_receiveQueues.remove(receiverMatcher);
}

void Connection::addWorkQueueMessageReceiver(ReceiverName receiverName, WorkQueue& workQueue, WorkQueueMessageReceiverBase& receiver, uint64_t destinationID)
{
    auto receiverMatcher = ReceiverMatcher::createWithZeroAsAnyDestination(receiverName, destinationID);

    auto receiveQueue = makeUnique<WorkQueueMessageReceiverQueue>(workQueue, receiver);
    Locker incomingMessagesLocker { m_incomingMessagesLock };
    enqueueMatchingMessagesToMessageReceiveQueue(*receiveQueue, receiverMatcher);
    m_receiveQueues.add(WTF::move(receiveQueue), receiverMatcher);
}

void Connection::removeWorkQueueMessageReceiver(ReceiverName receiverName, uint64_t destinationID)
{
    removeMessageReceiveQueue(ReceiverMatcher::createWithZeroAsAnyDestination(receiverName, destinationID));
}

void Connection::addMessageReceiver(FunctionDispatcher& dispatcher, MessageReceiver& receiver, ReceiverName receiverName, uint64_t destinationID)
{
    auto receiverMatcher = ReceiverMatcher::createWithZeroAsAnyDestination(receiverName, destinationID);
    auto receiveQueue = makeUnique<FunctionDispatcherQueue>(dispatcher, receiver);
    Locker incomingMessagesLocker { m_incomingMessagesLock };
    enqueueMatchingMessagesToMessageReceiveQueue(*receiveQueue, receiverMatcher);
    m_receiveQueues.add(WTF::move(receiveQueue), receiverMatcher);
}

void Connection::removeMessageReceiver(ReceiverName receiverName, uint64_t destinationID)
{
    removeMessageReceiveQueue(ReceiverMatcher::createWithZeroAsAnyDestination(receiverName, destinationID));
}

void Connection::addScriptExecutionContextMessageReceiver(ReceiverName receiverName, WebCore::ScriptExecutionContextIdentifier contextIdentifier, ThreadSafeMessageReceiver& receiver, uint64_t destinationID)
{
    auto receiverMatcher = ReceiverMatcher::createWithZeroAsAnyDestination(receiverName, destinationID);
    auto receiveQueue = makeUnique<ScriptExecutionContextQueue>(contextIdentifier, receiver);
    Locker incomingMessagesLocker { m_incomingMessagesLock };
    enqueueMatchingMessagesToMessageReceiveQueue(*receiveQueue, receiverMatcher);
    m_receiveQueues.add(WTF::move(receiveQueue), receiverMatcher);
}

void Connection::removeScriptExecutionContextMessageReceiver(ReceiverName receiverName, uint64_t destinationID)
{
    removeMessageReceiveQueue(ReceiverMatcher::createWithZeroAsAnyDestination(receiverName, destinationID));
}

template<typename MessageReceiverType>
void Connection::dispatchMessageReceiverMessage(MessageReceiverType& messageReceiver, UniqueRef<Decoder>&& decoder)
{
    bool didReceiveInvalidMessage = false;
    {
        MessageDispatchScope dispatchScope { *this };

        messageLog().add(decoder->messageName());

        if (decoder->isSyncMessage()) {
            auto replyEncoder = makeUniqueRef<Encoder>(MessageName::SyncMessageReply, decoder->syncRequestID().toUInt64());
            messageReceiver.didReceiveSyncMessage(*this, decoder.get(), replyEncoder);
            // If the message was not handled or handler tried to decode and marked it invalid, reply with
            // cancel message. For more info, see Connection:dispatchSyncMessage.
            std::unique_ptr remainingReplyEncoder = replyEncoder.moveToUniquePtr();
            if (remainingReplyEncoder)
                sendMessageImpl(makeUniqueRef<Encoder>(MessageName::CancelSyncMessageReply, decoder->syncRequestID().toUInt64()), { });
        } else {
            messageReceiver.didReceiveMessage(*this, decoder.get());
            if (decoder->isAsyncWithReplyMessage() && !decoder->wasHandled())
                sendAsyncReplyCancel(decoder->asyncReplyID());
        }

        didReceiveInvalidMessage = dispatchScope.didReceiveInvalidMessage() || !decoder->isValid();
    }

#if ENABLE(IPC_TESTING_API)
    if (decoder->hasErrorString())
        setErrorString(decoder->takeErrorString());

    if (m_ignoreInvalidMessageForTesting)
        return;
#endif
    // A failing message check is a legitimate runtime condition, but a decode failure here means
    // the encoder and decoder disagree, which is our own bug.
    ASSERT(decoder->isValid());
    if (didReceiveInvalidMessage && isValid())
        dispatchDidReceiveInvalidMessage(decoder->messageName(), decoder->indicesOfObjectsFailingDecoding());
}

template void Connection::dispatchMessageReceiverMessage<MessageReceiver>(MessageReceiver&, UniqueRef<Decoder>&&);
template void Connection::dispatchMessageReceiverMessage<WorkQueueMessageReceiverBase>(WorkQueueMessageReceiverBase&, UniqueRef<Decoder>&&);
template void Connection::dispatchMessageReceiverMessage<ThreadSafeMessageReceiver>(ThreadSafeMessageReceiver&, UniqueRef<Decoder>&&);

void Connection::setDidCloseOnConnectionWorkQueueCallback(DidCloseOnConnectionWorkQueueCallback callback)
{
    ASSERT(!m_isConnected);

    m_didCloseOnConnectionWorkQueueCallback = callback;
}

void Connection::setOutgoingMessageQueueIsGrowingLargeCallback(OutgoingMessageQueueIsGrowingLargeCallback&& callback)
{
    Locker locker { m_sendLock };
    m_outgoingMessageQueueIsGrowingLargeCallback = Box<OutgoingMessageQueueIsGrowingLargeCallback>::create(WTF::move(callback));
}

bool Connection::open(Client& client, SerialFunctionDispatcher& dispatcher)
{
    ASSERT(!m_client);
    if (!platformPrepareForOpen())
        return false;
    m_client = &client;
    m_syncState = SyncMessageState::getOrCreate(dispatcher);
    m_dispatcherIsMainRunLoop = &dispatcher == &RunLoop::mainSingleton();
    platformOpen();

    return true;
}

#if !USE(UNIX_DOMAIN_SOCKETS)
bool Connection::platformPrepareForOpen()
{
    return true;
}
#endif

Error Connection::flushSentMessages(Timeout timeout)
{
    Locker locker { m_sendLock };
    do {
        if (!isValid())
            return Error::InvalidConnection;
        if (!hasUnsentMessages())
            return Error::NoError;
        m_outgoingMessagesEmptyCondition.waitUntil(m_sendLock, timeout.deadline());
    } while (!timeout.didTimeOut());
    return Error::Timeout;
}

void Connection::invalidate()
{
    m_isValid = false;
    if (!m_client)
        return;
    assertIsOnDispatcher();
    m_client = nullptr;
    {
        Locker locker { m_sendLock };
        m_outgoingMessageQueueIsGrowingLargeCallback = nullptr;
    }
    RefPtr<SerialFunctionDispatcher> dispatcher;
    AsyncReplyHandlerMap asyncReplyHandlers;
    AsyncReplyHandlerWithDispatcherMap asyncReplyHandlersWithDispatchers;
    {
        Locker locker { m_incomingMessagesLock };
        if (m_syncState)
            dispatcher = this->dispatcher();
        m_syncState = nullptr;
        asyncReplyHandlers = std::exchange(m_asyncReplyHandlers, { });
        asyncReplyHandlersWithDispatchers = std::exchange(m_asyncReplyHandlerWithDispatchers, { });
    }

    // The handlers with a dispatcher of their own only post to it, so cancel them here, in order with
    // later cancellations. Cancel the other pending replies in a task of their own, so that their
    // handlers do not run inside the caller of invalidate().
    cancelAsyncReplyHandlers({ }, WTF::move(asyncReplyHandlersWithDispatchers));
    if (dispatcher) {
        dispatcher->dispatch([asyncReplyHandlers = WTF::move(asyncReplyHandlers)] mutable {
            cancelAsyncReplyHandlers(WTF::move(asyncReplyHandlers), { });
        });
    } else
        cancelAsyncReplyHandlers(WTF::move(asyncReplyHandlers), { });

    m_connectionQueue->dispatch([protectedThis = Ref { *this }]() mutable {
        protectedThis->platformInvalidate();
        protectedThis->clearOutgoingMessages();
    });
}

auto Connection::createSyncMessageEncoder(MessageName messageName, uint64_t destinationID) -> std::pair<UniqueRef<Encoder>, SyncRequestID>
{
    auto encoder = makeUniqueRef<Encoder>(messageName, destinationID);

    // Encode the sync request ID.
    auto syncRequestID = makeSyncRequestID();
    encoder.get() << syncRequestID;

    return { WTF::move(encoder), syncRequestID };
}

static std::atomic<bool> s_sendOnCallingThreadEnabled { false };

void Connection::enableSendOnCallingThread()
{
    s_sendOnCallingThreadEnabled.store(true, std::memory_order_relaxed);
}

bool Connection::sendOnCallingThreadEnabled()
{
    return s_sendOnCallingThreadEnabled.load(std::memory_order_relaxed);
}

void Connection::setSendOnCallingThreadEnabledForTesting(bool enabled)
{
    s_sendOnCallingThreadEnabled.store(enabled, std::memory_order_relaxed);
}

#if ENABLE(CORE_IPC_SIGNPOSTS)

static bool ipcSignpostsEnabled = false;

void Connection::forceEnableSignposts()
{
    ipcSignpostsEnabled = true;
}

bool Connection::signpostsEnabled()
{
    static bool hasReadPreferences = false;
    if (!hasReadPreferences) [[unlikely]] {
        if (!isInAuxiliaryProcess() && CFPreferencesGetAppBooleanValue(CFSTR("WebKitDebugIPCSignposts"), kCFPreferencesCurrentApplication, nullptr))
            ipcSignpostsEnabled = true;
        hasReadPreferences = true;
    }

    return ipcSignpostsEnabled;
}

static uintptr_t generateSignpostIdentifier()
{
    static std::atomic<uintptr_t> identifier;
    return ++identifier;
}

#endif

Error Connection::sendMessage(UniqueRef<Encoder>&& encoder, OptionSet<SendOption> sendOptions, std::optional<Thread::QOS> qos)
{
#if ENABLE(CORE_IPC_SIGNPOSTS)
    // Signposts can turn in to log message IPCs when emitted from WebContent. Don't emit a signpost
    // for log messages to avoid an infinite number of signposts.
    if (signpostsEnabled() && receiverName(encoder->messageName()) != IPC::ReceiverName::LogStream) [[unlikely]]
        WTFEmitSignpost(generateSignpostIdentifier(), IPCConnection, "sendMessage: %" PUBLIC_LOG_STRING, description(encoder->messageName()).characters());
#endif

    return sendMessageImpl(WTF::move(encoder), sendOptions, qos);
}

Error Connection::sendMessageImpl(UniqueRef<Encoder>&& encoder, OptionSet<SendOption> sendOptions, std::optional<Thread::QOS> qos)
{
    if (!isValid())
        return Error::InvalidConnection;

#if ENABLE(IPC_TESTING_API)
    if (isMainRunLoop()) {
        bool hasDeadObservers = false;
        for (WeakPtr observerWeakPtr : borrow(m_messageObservers)) {
            if (RefPtr observer = observerWeakPtr.get())
                observer->willSendMessage(encoder.get(), sendOptions);
            else
                hasDeadObservers = true;
        }
        if (hasDeadObservers)
            m_messageObservers.removeAllMatching([](auto& observer) { return !observer; });
    }
#endif

    if (isMainRunLoop() && m_inDispatchMessageMarkedToUseFullySynchronousModeForTesting && !encoder->isSyncMessage() && !(encoder->messageReceiverName() == ReceiverName::IPC)) {
        auto [wrappedMessage, syncRequestID] = createSyncMessageEncoder(MessageName::WrappedAsyncMessageForTesting, encoder->destinationID());
        wrappedMessage->setFullySynchronousModeForTesting();
        wrappedMessage->wrapForTesting(WTF::move(encoder));
        DecoderOrError result = sendSyncMessage(syncRequestID, WTF::move(wrappedMessage), Timeout::infinity(), { });
        return result.has_value() ? Error::NoError : result.error();
    }

#if ENABLE(IPC_TESTING_API)
    if (!sendOptions.contains(SendOption::IPCTestingMessage)) {
#endif
        if (sendOptions.contains(SendOption::DispatchMessageEvenWhenWaitingForSyncReply))
            ASSERT(encoder->isAllowedWhenWaitingForSyncReply());
        else if (sendOptions.contains(SendOption::DispatchMessageEvenWhenWaitingForUnboundedSyncReply))
            ASSERT(encoder->isAllowedWhenWaitingForUnboundedSyncReply());
        else if (encoder->messageName() != IPC::MessageName::WebPageProxy_HandleMessage) // HandleMessage is sent with and without DispatchMessageEvenWhenWaitingForSyncReply.
            ASSERT(!encoder->isAllowedWhenWaitingForSyncReply() && !encoder->isAllowedWhenWaitingForUnboundedSyncReply());
#if ENABLE(IPC_TESTING_API)
    }
#endif

    if (sendOptions.contains(SendOption::DispatchMessageEvenWhenWaitingForSyncReply)
        && (!m_onlySendMessagesAsDispatchWhenWaitingForSyncReplyWhenProcessingSuchAMessage
            || m_inDispatchMessageMarkedDispatchWhenWaitingForSyncReplyCount))
        encoder->setShouldDispatchMessageWhenWaitingForSyncReply(ShouldDispatchWhenWaitingForSyncReply::Yes);
    else if (sendOptions.contains(SendOption::DispatchMessageEvenWhenWaitingForUnboundedSyncReply))
        encoder->setShouldDispatchMessageWhenWaitingForSyncReply(ShouldDispatchWhenWaitingForSyncReply::YesDuringUnboundedIPC);

    auto messages = platformCreateOutgoingMessages(WTF::move(encoder));
    if (messages.isEmpty())
        return Error::FailedToEncodeMessageArguments;

    bool shouldDispatchMessageSend;
    size_t outgoingMessagesCount;
    bool shouldNotifyOfQueueGrowingLarge;
    Box<OutgoingMessageQueueIsGrowingLargeCallback> outgoingMessageQueueIsGrowingLargeCallback;
    unsigned maxOutgoingMessageNameCount = 0;
    ASCIILiteral maxOutgoingMessageName;
    {
        Locker locker { m_sendLock };
        if (m_receiverIsGone)
            return Error::InvalidConnection;
        shouldDispatchMessageSend = m_outgoingMessages.isEmpty();
        for (auto& message : borrow(messages))
            m_outgoingMessages.append(WTF::move(message));

#if PLATFORM(COCOA)
        if (shouldDispatchMessageSend && canSendOnCallingThread(qos)) {
            // Send the queued messages in order, with m_sendLock held, so that no other thread sends meanwhile.
            for (;;) {
                auto result = platformSendOutgoingMessage(m_outgoingMessages.first());
                if (result == PlatformSendResult::Done) {
                    m_outgoingMessages.removeFirst();
                    if (m_outgoingMessages.isEmpty())
                        return Error::NoError;
                } else if (result == PlatformSendResult::ReceiverIsGone) {
                    markReceiverGone();
                    return Error::InvalidConnection;
                } else {
                    ASSERT(result == PlatformSendResult::ReceiverIsFull);
                    // The rest stays queued; don't dispatch sendOutgoingMessages() to retry immediately on
                    // the full port. The send source's send-possible notification will drain the queue.
                    shouldDispatchMessageSend = false;
                    break;
                }
            }
        }
#endif
        outgoingMessagesCount = m_outgoingMessages.size();
        shouldNotifyOfQueueGrowingLarge = m_outgoingMessageQueueIsGrowingLargeCallback && outgoingMessagesCount > largeOutgoingMessageQueueCountThreshold && (MonotonicTime::now() - m_lastOutgoingMessageQueueIsGrowingLargeCallbackCallTime) >= largeOutgoingMessageQueueTimeThreshold;
        if (shouldNotifyOfQueueGrowingLarge) {
            outgoingMessageQueueIsGrowingLargeCallback = m_outgoingMessageQueueIsGrowingLargeCallback;
            HashCountedSet<ASCIILiteral> outgoingMessageNameCounts;
            for (auto& message : m_outgoingMessages) {
                auto name = description(message->messageName());
                auto result = outgoingMessageNameCounts.add(name);
                auto count = result.iterator->value;
                if (count > maxOutgoingMessageNameCount) {
                    maxOutgoingMessageNameCount = count;
                    maxOutgoingMessageName = name;
                }
            }
            m_lastOutgoingMessageQueueIsGrowingLargeCallbackCallTime = MonotonicTime::now();
        }
    }

    if (shouldNotifyOfQueueGrowingLarge) {
#if OS(DARWIN)
        RELEASE_LOG_ERROR(IPC, "Connection::sendMessage(): Too many messages (%zu) in the queue to remote PID: %d (most common: %u %" PUBLIC_LOG_STRING " messages), notifying client", outgoingMessagesCount, remoteProcessID(), maxOutgoingMessageNameCount, maxOutgoingMessageName);
#else
        RELEASE_LOG_ERROR(IPC, "Connection::sendMessage(): Too many messages (%zu) in the queue, notifying client (most common: %u %" PUBLIC_LOG_STRING " messages)", outgoingMessagesCount, maxOutgoingMessageNameCount, maxOutgoingMessageName);
#endif
        (*outgoingMessageQueueIsGrowingLargeCallback)();
    }

    // It's not clear if calling dispatchWithQOS() will do anything if Connection::sendOutgoingMessages() is already running.
    if (shouldDispatchMessageSend || qos) {
        auto sendOutgoingMessages = [protectedThis = Ref { *this }]() mutable {
            protectedThis->sendOutgoingMessages();
        };

        if (qos)
            m_connectionQueue->dispatchWithQOS(WTF::move(sendOutgoingMessages), *qos);
        else
            m_connectionQueue->dispatch(WTF::move(sendOutgoingMessages));
    }

    return Error::NoError;
}

Error Connection::sendMessageWithAsyncReply(UniqueRef<Encoder>&& encoder, AsyncReplyHandler replyHandler, OptionSet<SendOption> sendOptions, std::optional<Thread::QOS> qos)
{
    ASSERT(messageIsAsyncWithReply(encoder->messageName()));
    ASSERT(replyHandler.replyID);
    ASSERT(replyHandler.completionHandler);
    auto replyID = *replyHandler.replyID;

#if ENABLE(CORE_IPC_SIGNPOSTS)
    if (signpostsEnabled()) [[unlikely]] {
        auto signpostIdentifier = generateSignpostIdentifier();
        WTFBeginSignpost(signpostIdentifier, IPCConnection, "sendMessageWithAsyncReply: %" PUBLIC_LOG_STRING, description(encoder->messageName()).characters());

        replyHandler.completionHandler = CompletionHandler<void(Connection*, Decoder*)>([signpostIdentifier, handler = WTF::move(replyHandler.completionHandler)](Connection* connection, Decoder *decoder) mutable {
            WTFEndSignpost(signpostIdentifier, IPCConnection);
            handler(connection, decoder);
        });
    }
#endif

    addAsyncReplyHandler(WTF::move(replyHandler));

    auto error = sendMessageImpl(WTF::move(encoder), sendOptions, qos);
    if (error == Error::NoError)
        return Error::NoError;

    // replyHandlerToCancel might be already cancelled if invalidate() happened in-between.
    if (auto replyHandlerToCancel = takeAsyncReplyHandler(replyID)) {
        // FIXME: Current contract is that completionHandler is called on the connection run loop.
        // This does not make sense. However, this needs a change that is done later.
        RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(replyHandlerToCancel)]() mutable {
            completionHandler(nullptr, nullptr);
        });
    }
    return error;
}

Error Connection::sendMessageWithAsyncReplyWithDispatcher(UniqueRef<Encoder>&& encoder, AsyncReplyHandlerWithDispatcher&& replyHandler, OptionSet<SendOption> sendOptions, std::optional<Thread::QOS> qos)
{
    ASSERT(messageIsAsyncWithReply(encoder->messageName()));
    ASSERT(replyHandler.replyID);
    ASSERT(replyHandler.completionHandler);
    auto replyID = *replyHandler.replyID;
    addAsyncReplyHandlerWithDispatcher(WTF::move(replyHandler));
    auto error = sendMessage(WTF::move(encoder), sendOptions, qos);
    if (error == Error::NoError)
        return Error::NoError;

    if (auto replyHandlerToCancel = takeAsyncReplyHandlerWithDispatcher(replyID))
        replyHandlerToCancel(nullptr, nullptr);
    return error;
}

Error Connection::sendSyncReply(UniqueRef<Encoder>&& encoder)
{
    return sendMessageImpl(WTF::move(encoder), { });
}

void Connection::sendAsyncReplyCancel(AsyncReplyID replyID)
{
    sendMessageImpl(makeUniqueRef<Encoder>(MessageName::CancelAsyncReply, replyID.toUInt64()), { });
}

Timeout Connection::timeoutRespectingIgnoreTimeoutsForTesting(Timeout timeout) const
{
    return m_ignoreTimeoutsForTesting ? Timeout::infinity() : timeout;
}

ASCIILiteral Connection::WaitForMessageState::description() const
{
    if (!messageName)
        return "<any async reply that can dispatch out of order>"_s;
    return IPC::description(*messageName);
}

// Waiting for an async reply completes also when the reply is cancelled.
bool Connection::isWaitedForMessage(const WaitForMessageState& waitingForMessage, const Decoder& message)
{
    if (!waitingForMessage.messageName)
        return isAsyncReplyThatCanDispatchOutOfOrder(message);
    if (message.destinationID() != waitingForMessage.destinationID)
        return false;
    if (message.messageName() == *waitingForMessage.messageName)
        return true;
    return message.messageName() == MessageName::CancelAsyncReply && messageIsReplyToAsyncWithReply(*waitingForMessage.messageName);
}

bool Connection::isAsyncReplyThatCanDispatchOutOfOrder(const Decoder& message)
{
    if (!message.isAsyncReplyMessage() && message.messageName() != MessageName::CancelAsyncReply)
        return false;
    if (!AtomicObjectIdentifier<AsyncReplyIDType>::isValidIdentifier(message.destinationID()))
        return false;
    auto it = m_asyncReplyHandlers.find(AtomicObjectIdentifier<AsyncReplyIDType>(message.destinationID()));
    return it != m_asyncReplyHandlers.end() && it->value.replyCanDispatchOutOfOrder;
}

auto Connection::waitForMessage(MessageName messageName, uint64_t destinationID, Timeout timeout, OptionSet<WaitForOption> waitForOptions) -> DecoderOrError
{
    WaitForMessageState waitingForMessage(messageName, destinationID, waitForOptions);
    return waitForMessage(waitingForMessage, timeout);
}

auto Connection::waitForAnyAsyncReplyThatCanDispatchOutOfOrder(Timeout timeout) -> DecoderOrError
{
    WaitForMessageState waitingForMessage(std::nullopt, 0, { });
    return waitForMessage(waitingForMessage, timeout);
}

Error Connection::waitForAnyAsyncReplyAndDispatchImmediately(Timeout timeout)
{
    auto decoderOrError = waitForAnyAsyncReplyThatCanDispatchOutOfOrder(timeout);
    if (!decoderOrError.has_value())
        return decoderOrError.error();

    auto& decoder = decoderOrError.value().get();
    bool isCancel = decoder.messageName() == MessageName::CancelAsyncReply;
    ASSERT(decoder.isAsyncReplyMessage() || isCancel);
    auto handler = takeAsyncReplyHandler(AtomicObjectIdentifier<AsyncReplyIDType>(decoder.destinationID()));
    if (!handler) {
        ASSERT_NOT_REACHED();
        return Error::FailedToFindReplyHandler;
    }
    handler(this, isCancel ? nullptr : &decoder);
    return Error::NoError;
}

auto Connection::waitForMessage(WaitForMessageState& waitingForMessage, Timeout timeout) -> DecoderOrError
{
    if (!isValid())
        return makeUnexpected(Error::InvalidConnection);

#if ENABLE(CORE_IPC_SIGNPOSTS)
    uintptr_t signpostIdentifier = 0;
    if (signpostsEnabled()) [[unlikely]] {
        signpostIdentifier = generateSignpostIdentifier();
        WTFBeginSignpost(signpostIdentifier, IPCConnection, "waitForMessage: %" PUBLIC_LOG_STRING, waitingForMessage.description().characters());
    }

    auto endSignpost = makeScopeExit([signpostIdentifier] {
        if (signpostIdentifier) [[unlikely]]
            WTFEndSignpost(signpostIdentifier, IPCConnection);
    });
#endif

    assertIsOnDispatcher();
    Ref protectedThis { *this };

    timeout = timeoutRespectingIgnoreTimeoutsForTesting(timeout);

    {
        Locker locker { m_waitForMessageLock };

        // We don't support having multiple clients waiting for messages.
        ASSERT(!m_waitingForMessage);
        if (m_waitingForMessage)
            return makeUnexpected(Error::MultipleWaitingClients);

        // If the connection is already invalidated, don't even start waiting.
        // Once m_waitingForMessage is set, messageWaitingInterrupted will cover this instead.
        if (!m_shouldWaitForMessages)
            return makeUnexpected(Error::AttemptingToWaitOnClosedConnection);

        bool hasIncomingSynchronousMessage = false;

        // First, check if this message is already in the incoming messages queue.
        {
            Locker locker { m_incomingMessagesLock };
            for (auto it = m_incomingMessages.begin(), end = m_incomingMessages.end(); it != end; ++it) {
                UniqueRef<Decoder>& message = *it;

                if (isWaitedForMessage(waitingForMessage, message)) {
                    UniqueRef<Decoder> returnedMessage = WTF::move(message);

                    m_incomingMessages.remove(it);
                    return { WTF::move(returnedMessage) };
                }

                if (message->isSyncMessage())
                    hasIncomingSynchronousMessage = true;
            }
        }

        // Don't even start waiting if we have InterruptWaitingIfSyncMessageArrives and there's a sync message already in the queue.
        if (hasIncomingSynchronousMessage && waitingForMessage.waitForOptions.contains(WaitForOption::InterruptWaitingIfSyncMessageArrives))
            return makeUnexpected(Error::SyncMessageInterruptedWait);

        m_waitingForMessage = &waitingForMessage;
    }

    SetForScope isWaitingForMessage { m_isWaitingForMessage, true };

    // Now wait for it to be set.
    std::optional<MessageIdentifier> decoderIdentifier;
    while (true) {
        // Handle any messages that are blocked on a response from us.
        protect(m_syncState)->dispatchMessages();

        Locker locker { m_waitForMessageLock };

        if (m_waitingForMessage->wasDispatched) {
            m_waitingForMessage = nullptr;
            return makeUnexpected(Error::WaitingOnAlreadyDispatchedMessage);
        }

        bool didTimeout = false;
        if (!m_waitingForMessage->decoder) {
            if (m_inDispatchSyncMessageCount && !timeout.isInfinity()) [[unlikely]] {
                RELEASE_LOG_ERROR(IPC, "Connection::waitForMessage(%" PUBLIC_LOG_STRING "): Exiting immediately, since we're handling a sync message already", waitingForMessage.description());
                m_waitingForMessage = nullptr;
                return makeUnexpected(Error::AttemptingToWaitInsideSyncMessageHandling);
            }

            if (!isValid()) {
                m_waitingForMessage = nullptr;
                return makeUnexpected(Error::InvalidConnection);
            }

            didTimeout = !m_waitForMessageCondition.waitUntil(m_waitForMessageLock, timeout.deadline());
        }

        // Check `decoder` before `didTimeout` because the receive thread can set it after the wait times out.
        if (m_waitingForMessage->decoder) {
            decoderIdentifier = m_waitingForMessage->decoderIdentifier;
            break;
        }

        if (didTimeout) {
            m_waitingForMessage = nullptr;
            return makeUnexpected(Error::Timeout);
        }
        if (m_waitingForMessage->messageWaitingInterrupted) {
            m_waitingForMessage = nullptr;
            if (m_shouldWaitForMessages)
                return makeUnexpected(Error::SyncMessageInterruptedWait);
            return makeUnexpected(Error::AttemptingToWaitOnClosedConnection);
        }
    }

    // Messages queued before the waited-for message arrived stay ahead of it.
    protect(m_syncState)->dispatchMessagesQueuedBefore(*decoderIdentifier);

    Locker locker { m_waitForMessageLock };
    std::unique_ptr<Decoder> decoder = WTF::move(m_waitingForMessage->decoder);
    m_waitingForMessage = nullptr;
    if (!decoder)
        return makeUnexpected(Error::WaitingOnAlreadyDispatchedMessage);
    return makeUniqueRefFromNonNullUniquePtr(WTF::move(decoder));
}

bool Connection::pushPendingSyncRequestID(SyncRequestID syncRequestID)
{
    {
        Locker locker { m_syncReplyStateLock };
        if (!m_shouldWaitForSyncReplies)
            return false;
        m_pendingSyncReplies.append(PendingSyncReply(syncRequestID));
    }
    ++m_inSendSyncCount;
    return true;
}

void Connection::popPendingSyncRequestID(SyncRequestID syncRequestID)
{
    --m_inSendSyncCount;
    Locker locker { m_syncReplyStateLock };
    ASSERT_UNUSED(syncRequestID, m_pendingSyncReplies.last().syncRequestID == syncRequestID);
    m_pendingSyncReplies.removeLast();
}

auto Connection::sendSyncMessage(SyncRequestID syncRequestID, UniqueRef<Encoder>&& encoder, Timeout timeout, OptionSet<SendSyncOption> sendSyncOptions) -> DecoderOrError
{
    if (!isValid()) {
        didFailToSendSyncMessage(Error::InvalidConnection);
        return makeUnexpected(Error::InvalidConnection);
    }
    assertIsOnDispatcher();
    if (!pushPendingSyncRequestID(syncRequestID)) {
        didFailToSendSyncMessage(Error::CantWaitForSyncReplies);
        return makeUnexpected(Error::CantWaitForSyncReplies);
    }

    // First send the message.
    OptionSet<SendOption> sendOptions = IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply;
    if (sendSyncOptions.contains(SendSyncOption::ForceDispatchWhenDestinationIsWaitingForUnboundedSyncReply))
        sendOptions = sendOptions | IPC::SendOption::DispatchMessageEvenWhenWaitingForUnboundedSyncReply;

    if (sendSyncOptions.contains(IPC::SendSyncOption::MaintainOrderingWithAsyncMessages))
        encoder->setShouldMaintainOrderingWithAsyncMessages();

    auto messageName = encoder->messageName();

#if ENABLE(CORE_IPC_SIGNPOSTS)
    uintptr_t signpostIdentifier = 0;
    if (signpostsEnabled()) [[unlikely]] {
        signpostIdentifier = generateSignpostIdentifier();
        WTFBeginSignpost(signpostIdentifier, IPCConnection, "sendSyncMessage: %" PUBLIC_LOG_STRING, description(messageName).characters());
    }
#endif

    auto cleanup = makeScopeExit([&] {
#if ENABLE(CORE_IPC_SIGNPOSTS)
        if (signpostIdentifier) [[unlikely]]
            WTFEndSignpost(signpostIdentifier, IPCConnection);
#endif
        popPendingSyncRequestID(syncRequestID);
    });

    // Since sync IPC is blocking the current thread, make sure we use the same priority for the IPC sending thread
    // as the current thread.
    auto sendError = sendMessageImpl(WTF::move(encoder), sendOptions, Thread::currentThreadQOS().value_or(Thread::QOS::Default));
    if (sendError != Error::NoError) {
        didFailToSendSyncMessage(sendError);
        return makeUnexpected(sendError);
    }

    // Then wait for a reply. Waiting for a reply could involve dispatching incoming sync messages, so
    // keep an extra reference to the connection here in case it's invalidated.
    Ref<Connection> protect(*this);
    auto replyOrError = waitForSyncReply(syncRequestID, messageName, timeout, sendSyncOptions);

    if (!replyOrError.has_value()) {
        if (replyOrError.error() == Error::NoError)
            replyOrError = makeUnexpected(Error::Unspecified);
        didFailToSendSyncMessage(replyOrError.error());
    }

    return replyOrError;
}

auto Connection::waitForSyncReply(SyncRequestID syncRequestID, MessageName messageName, Timeout timeout, OptionSet<SendSyncOption> sendSyncOptions) -> DecoderOrError
{
    timeout = timeoutRespectingIgnoreTimeoutsForTesting(timeout);

    bool timedOut = false;
    while (!timedOut) {
        // First, check if we have any messages that we need to process.
        protect(m_syncState)->dispatchMessages();

        {
            Locker locker { m_syncReplyStateLock };

            // Second, check if there is a sync reply at the top of the stack.
            ASSERT(!m_pendingSyncReplies.isEmpty());

            ASSERT_UNUSED(syncRequestID, m_pendingSyncReplies.last().syncRequestID == syncRequestID);

            // We found the sync reply.
            if (m_pendingSyncReplies.last().replyDecoder) {
                auto replyDecoder = std::exchange(m_pendingSyncReplies.last().replyDecoder, nullptr);
                if (auto identifierOfLastMessageToDispatchBeforeSyncReply = m_pendingSyncReplies.last().identifierOfLastMessageToDispatchBeforeSyncReply) {
                    locker.unlockEarly();

                    // Dispatch messages (that return true for shouldDispatchMessageWhenWaitingForSyncReply()) that
                    // were received before this sync reply, in order to maintain ordering.
                    protect(m_syncState)->dispatchMessagesUntil(*identifierOfLastMessageToDispatchBeforeSyncReply);
                }

                return makeUniqueRefFromNonNullUniquePtr(WTF::move(replyDecoder));
            }

            // The connection was closed.
            if (!m_shouldWaitForSyncReplies)
                return makeUnexpected(Error::InvalidConnection);
        }

        // Processing a sync message could cause the connection to be invalidated.
        // (If the handler ends up calling Connection::invalidate).
        // If that happens, we need to stop waiting, or we'll hang since we won't get
        // any more incoming messages.
        if (!isValid()) {
            RELEASE_LOG_ERROR(IPC, "Connection::waitForSyncReply: Connection no longer valid, id=%" PRIu64, syncRequestID.toUInt64());
            return makeUnexpected(Error::InvalidConnection);
        }

        // We didn't find a sync reply yet, keep waiting.
        // This allows the WebProcess to still serve clients while waiting for the message to return.
        // Notably, it can continue to process accessibility requests, which are on the main thread.
        timedOut = !protect(m_syncState)->wait(timeout);
    }

#if OS(DARWIN)
    RELEASE_LOG_ERROR(IPC, "Connection::waitForSyncReply: Timed-out while waiting for reply for %" PUBLIC_LOG_STRING " from process %d, id=%" PRIu64, description(messageName), remoteProcessID(), syncRequestID.toUInt64());
#else
    RELEASE_LOG_ERROR(IPC, "Connection::waitForSyncReply: Timed-out while waiting for reply for %s, id=%" PRIu64, description(messageName), syncRequestID.toUInt64());
#endif

    return makeUnexpected(Error::Timeout);
}

void Connection::processIncomingSyncReply(UniqueRef<Decoder> decoder)
{
    {
        Locker locker { m_syncReplyStateLock };

        // Go through the stack of sync requests that have pending replies and see which one
        // this reply is for.
        Borrow borrowedPendingSyncReplies = m_pendingSyncReplies;
        for (size_t i = m_pendingSyncReplies.size(); i > 0; --i) {
            PendingSyncReply& pendingSyncReply = borrowedPendingSyncReplies[i - 1];

            if (pendingSyncReply.syncRequestID->toUInt64() != decoder->destinationID())
                continue;

            ASSERT(!pendingSyncReply.replyDecoder);

            pendingSyncReply.replyDecoder = decoder.moveToUniquePtr();

            {
                Locker incomingMessagesLocker { m_incomingMessagesLock };
                if (RefPtr syncState = m_syncState) {
                    // Keep track of the last message (that returns true for shouldDispatchMessageWhenWaitingForSyncReply())
                    // we've received before this sync reply. This is to make sure that we dispatch all messages up to this
                    // one, before the sync reply, to maintain ordering.
                    pendingSyncReply.identifierOfLastMessageToDispatchBeforeSyncReply = syncState->identifierOfLastMessageToDispatchWhileWaitingForSyncReply();

                    // We got a reply to the last send message, wake up the client run loop so it can be processed.
                    if (i == m_pendingSyncReplies.size())
                        syncState->wakeUpClientRunLoop();
                }
            }
            return;
        }
    }

    // If we get here, it means we got a reply for a message that wasn't in the sync request stack or map.
    // This can happen if the send timed out, so it's fine to ignore.
}

void Connection::processIncomingMessage(UniqueRef<Decoder> message)
{
    // Declared before the lockers, so that the waiting thread and the main run loop are woken after the locks are
    // released, and don't immediately block on them.
    DeferredMainRunLoopDispatcher deferredMainRunLoopDispatcher;
    bool shouldNotifyWaitForMessageCondition = false;
    auto notifyWaitForMessageCondition = makeScopeExit([&] {
        if (shouldNotifyWaitForMessageCondition)
            m_waitForMessageCondition.notifyOne();
    });

    // FIXME: These are practically the same mutex, so maybe they could be merged.
    Locker waitForMessagesLocker { m_waitForMessageLock };

    Locker incomingMessagesLocker { m_incomingMessagesLock };

    if (auto* receiveQueue = m_receiveQueues.get(message.get())) {
        receiveQueue->enqueueMessage(*this, WTF::move(message));
        return;
    }

    if (!message->isValid()) {
        incomingMessagesLocker.unlockEarly();
        waitForMessagesLocker.unlockEarly();
        // If the message is invalid, we could send back a SyncMessageError. In case the message
        // would need a reply, we do not cancel it as we don't know the destination to cancel it
        // with. Currently ther is no use-case to handle invalid messages.
        dispatchDidReceiveInvalidMessage(message->messageName(), message->indicesOfObjectsFailingDecoding());
        return;
    }

    if (message->messageName() == MessageName::SyncMessageReply || message->messageName() == MessageName::CancelSyncMessageReply) {
        incomingMessagesLocker.unlockEarly();
        waitForMessagesLocker.unlockEarly();
        processIncomingSyncReply(WTF::move(message));
        return;
    }

    RefPtr syncState = m_syncState;
    if (!syncState)
        return;

    // A CancelAsyncReply for a dispatcher-registered reply handler must be handled here so the
    // cancellation runs on the registered dispatcher. Handlers registered without a dispatcher are
    // cancelled later in dispatchMessage().
    bool isAsyncReplyCancel = message->messageName() == MessageName::CancelAsyncReply;
    if (message->isAsyncReplyMessage() || isAsyncReplyCancel) {
        // Disallow async replies and async reply cancels with invalid destinationIDs to be sent
        if (!AtomicObjectIdentifier<AsyncReplyIDType>::isValidIdentifier(message->destinationID())) {
            // Drop our SyncMessageState reference while still holding m_incomingMessagesLock. Otherwise the
            // ~SyncMessageState triggered by this last deref would run without the lock and could race with
            // invalidate() dropping its own reference (both under m_incomingMessagesLock) on the dispatcher thread.
            syncState = nullptr;
            incomingMessagesLocker.unlockEarly();
            waitForMessagesLocker.unlockEarly();
#if ENABLE(IPC_TESTING_API)
            // Don't terminate WebContent sender for IPC Testing
            if (m_ignoreInvalidMessageForTesting)
                return;
#endif
            dispatchDidReceiveInvalidMessage(message->messageName(), message->indicesOfObjectsFailingDecoding());
            return;
        }
        if (auto replyHandlerWithDispatcher = takeAsyncReplyHandlerWithDispatcherWithLockHeld(AtomicObjectIdentifier<AsyncReplyIDType>(message->destinationID()))) {
            // Drop our SyncMessageState reference while still holding m_incomingMessagesLock, before unlocking to
            // run the reply handler. Otherwise the ~SyncMessageState triggered by this last deref would run without
            // the lock and could race with invalidate() dropping its own reference on the dispatcher thread.
            syncState = nullptr;
            incomingMessagesLocker.unlockEarly();
            waitForMessagesLocker.unlockEarly();

            // Invoking with a null decoder runs the handler with the default ("cancelled") reply arguments.
            if (isAsyncReplyCancel)
                replyHandlerWithDispatcher(this, nullptr);
            else
                replyHandlerWithDispatcher(this, message.moveToUniquePtr());
            return;
        }
        // Fallback to default case, error handling will be performed in dispatchMessage().
    }

    // All paths below return with the locks held, so this is reset before they are released.
    SetForScope deferMainRunLoopDispatches { m_deferredMainRunLoopDispatcher, &deferredMainRunLoopDispatcher };

    if (message->isSyncMessage()) {
        Locker locker { m_incomingSyncMessageCallbackLock };

        for (auto& callback : borrow(m_incomingSyncMessageCallbacks).values())
            m_incomingSyncMessageCallbackQueue->dispatch(WTF::move(callback));

        m_incomingSyncMessageCallbacks.clear();
    }

    // Check if we're waiting for this message, or if we need to interrupt waiting due to an incoming sync message.
    if (m_waitingForMessage && !m_waitingForMessage->decoder && !m_waitingForMessage->wasDispatched) {
        if (isWaitedForMessage(*m_waitingForMessage, message)) {
            m_waitingForMessage->decoder = message.moveToUniquePtr();
            m_waitingForMessage->decoderIdentifier = MessageIdentifier::generate();
            ASSERT(m_waitingForMessage->decoder);
            shouldNotifyWaitForMessageCondition = true;
            return;
        }

        if (m_waitingForMessage->waitForOptions.contains(WaitForOption::DispatchIncomingSyncMessagesWhileWaiting) && message->isSyncMessage() && syncState->processIncomingMessage(*this, message)) {
            shouldNotifyWaitForMessageCondition = true;
            return;
        }

        if (m_waitingForMessage->waitForOptions.contains(WaitForOption::InterruptWaitingIfSyncMessageArrives) && message->isSyncMessage()) {
            m_waitingForMessage->messageWaitingInterrupted = true;
            shouldNotifyWaitForMessageCondition = true;
            enqueueIncomingMessage(WTF::move(message));
            return;
        }
    }

    if ((message->shouldDispatchMessageWhenWaitingForSyncReply() == ShouldDispatchWhenWaitingForSyncReply::YesDuringUnboundedIPC && !message->isAllowedWhenWaitingForUnboundedSyncReply()) || (message->shouldDispatchMessageWhenWaitingForSyncReply() == ShouldDispatchWhenWaitingForSyncReply::Yes && !message->isAllowedWhenWaitingForSyncReply())) {
        dispatchDidReceiveInvalidMessage(message->messageName(), message->indicesOfObjectsFailingDecoding());
        return;
    }

    // Check if this is a sync message or if it's a message that should be dispatched even when waiting for
    // a sync reply. If it is, and we're waiting for a sync reply this message needs to be dispatched.
    // If we don't we'll end up with a deadlock where both sync message senders are stuck waiting for a reply.
    if (syncState->processIncomingMessage(*this, message))
        return;

    enqueueIncomingMessage(WTF::move(message));
}

uint64_t Connection::installIncomingSyncMessageCallback(WTF::Function<void ()>&& callback)
{
    Locker locker { m_incomingSyncMessageCallbackLock };

    m_nextIncomingSyncMessageCallbackID++;

    if (!m_incomingSyncMessageCallbackQueue)
        lazyInitialize(m_incomingSyncMessageCallbackQueue, WorkQueue::create("com.apple.WebKit.IPC.IncomingSyncMessageCallbackQueue"_s));

    m_incomingSyncMessageCallbacks.add(m_nextIncomingSyncMessageCallbackID, WTF::move(callback));

    return m_nextIncomingSyncMessageCallbackID;
}

void Connection::uninstallIncomingSyncMessageCallback(uint64_t callbackID)
{
    Locker locker { m_incomingSyncMessageCallbackLock };
    m_incomingSyncMessageCallbacks.remove(callbackID);
}

bool Connection::hasIncomingSyncMessage()
{
    Locker locker { m_incomingMessagesLock };

    for (auto& message : m_incomingMessages) {
        if (message->isSyncMessage())
            return true;
    }

    return false;
}

void Connection::enableIncomingMessagesThrottling()
{
    if (isIncomingMessagesThrottlingEnabled())
        return;
    m_incomingMessagesThrottlingLevel = 0;
}

#if ENABLE(IPC_TESTING_API)
void Connection::addMessageObserver(const MessageObserver& observer)
{
    m_messageObservers.append(observer);
}

void Connection::dispatchIncomingMessageForTesting(UniqueRef<Decoder>&& decoder)
{
    m_connectionQueue->dispatch([protectedThis = Ref { *this }, decoder = WTF::move(decoder)]() mutable {
        protectedThis->processIncomingMessage(WTF::move(decoder));
    });
}
#endif

void Connection::connectionDidClose()
{
    assertIsCurrent(m_connectionQueue.get());
    ASSERT(!m_isValid);
    {
        Locker locker { m_waitForMessageLock };
        // close() can be called more than once, for example by the receive path when the peer closes the
        // connection and by a user of the connection on another thread.
        if (!m_shouldWaitForMessages)
            return;
        m_shouldWaitForMessages = false;
    }

    platformInvalidate();

    bool hasPendingWaiters = false;
    {
        Locker locker { m_syncReplyStateLock };

        ASSERT(m_shouldWaitForSyncReplies);
        m_shouldWaitForSyncReplies = false;

        hasPendingWaiters = !m_pendingSyncReplies.isEmpty();
    }

    if (hasPendingWaiters) {
        Locker locker { m_incomingMessagesLock };
        if (RefPtr syncState = m_syncState)
            syncState->wakeUpClientRunLoop();
    }

    {
        Locker locker { m_waitForMessageLock };
        if (m_waitingForMessage)
            m_waitingForMessage->messageWaitingInterrupted = true;
    }
    m_waitForMessageCondition.notifyAll();

    clearOutgoingMessages();

    if (m_didCloseOnConnectionWorkQueueCallback)
        m_didCloseOnConnectionWorkQueueCallback(this);

    dispatchDidCloseAndInvalidate();
}

#if PLATFORM(COCOA)

bool Connection::canSendOnCallingThread(std::optional<Thread::QOS> qos) const
{
    if (!sendOnCallingThreadEnabled())
        return false;
    if (!platformCanSendOutgoingMessages())
        return false;
    // Never send at a lower QoS than the connection queue or the requested one, or from a thread without a QoS class.
    // Lower Thread::QOS values are higher QoS classes.
    auto requiredQOS = std::min(m_connectionQueueQOS, qos.value_or(m_connectionQueueQOS));
    auto currentQOS = Thread::currentThreadQOS();
    return currentQOS && *currentQOS <= requiredQOS;
}

#endif // PLATFORM(COCOA)

void Connection::sendOutgoingMessages()
{
    assertIsCurrent(m_connectionQueue.get());

    Locker locker { m_sendLock };
    while (platformCanSendOutgoingMessages() && !m_outgoingMessages.isEmpty()) {
        // Drops m_sendLock while it sends, so that other threads can queue messages in the meantime.
        auto result = sendFirstOutgoingMessage(locker);
        if (result == PlatformSendResult::ReceiverIsFull)
            break;
        if (result == PlatformSendResult::ReceiverIsGone)
            markReceiverGone();
    }

#if !PLATFORM(COCOA)
    m_sendInProgress = platformHasMessageInFlight();
#endif
    if (!hasUnsentMessages())
        m_outgoingMessagesEmptyCondition.notifyAll();
}

#if !PLATFORM(COCOA)
auto Connection::sendFirstOutgoingMessage(Locker<SendLock>& locker) -> PlatformSendResult
{
    // Only the connection queue sends, so the message can be sent without m_sendLock.
    auto message = m_outgoingMessages.takeFirst();
    m_sendInProgress = true;
    auto result = [&] {
        DropLockForScope unlocker { locker };
        return platformSendOutgoingMessage(message);
    }();
    m_sendInProgress = platformHasMessageInFlight();
    if (result == PlatformSendResult::ReceiverIsFull)
        m_outgoingMessages.prepend(WTF::move(message));
    return result;
}
#endif

bool Connection::hasUnsentMessages() const
{
#if !PLATFORM(COCOA)
    if (m_sendInProgress)
        return true;
#endif
    return !m_outgoingMessages.isEmpty() || m_receiverIsGone;
}

void Connection::markReceiverGone()
{
    // No message can be sent anymore, so drop them all. This releases the send rights that they carry.
    // For example, a queued InitializeConnection message carries the send right to this connection's
    // receive port, and this connection only gets the no-senders notification that closes it once that
    // send right is released.
    m_receiverIsGone = true;
    m_outgoingMessages.clear();
}

void Connection::clearOutgoingMessages()
{
    // Declared before the locker, so that the dropped messages are destroyed after m_sendLock is
    // released. Destroying a message makes syscalls.
    Deque<OutgoingMessage> droppedMessages;
    Locker locker { m_sendLock };
    droppedMessages = std::exchange(m_outgoingMessages, { });
#if !PLATFORM(COCOA)
    m_sendInProgress = false;
#endif
    m_outgoingMessagesEmptyCondition.notifyAll();
}

void Connection::dispatchSyncMessage(Decoder& decoder)
{
    assertIsOnDispatcher();
    ASSERT(decoder.isSyncMessage());

    ++m_inDispatchSyncMessageCount;
    auto decrementSyncMessageCount = makeScopeExit([&] {
        ASSERT(m_inDispatchSyncMessageCount);
        --m_inDispatchSyncMessageCount;
    });

    UniqueRef replyEncoder = makeUniqueRef<Encoder>(MessageName::SyncMessageReply, decoder.syncRequestID().toUInt64());
    if (decoder.messageName() == MessageName::WrappedAsyncMessageForTesting) {
        if (m_fullySynchronousModeIsAllowedForTesting) {
            std::unique_ptr<Decoder> unwrappedDecoder = Decoder::unwrapForTesting(decoder);
            RELEASE_ASSERT(unwrappedDecoder);
            processIncomingMessage(makeUniqueRefFromNonNullUniquePtr(WTF::move(unwrappedDecoder)));
            protect(m_syncState)->dispatchMessages();
            sendMessageImpl(WTF::move(replyEncoder), { });
        } else
            decoder.markInvalid();
    } else
        protect(client())->didReceiveSyncMessage(*this, decoder, replyEncoder);

    // If the message was not handled, i.e. replyEncoder was not consumed, reply with cancel
    // message. We do not distinquish between a decode failure and failure to find a
    // destination, as there would be an observable difference when sending malformed message to
    // non-existing id (cancel) and sending malformed message to existing id (decoding error).
    // FIXME: Using potentially moved-from UniquePtr is not nice but at the moment well-defined.
    // In later work, the encoder will be removed altogether.
    std::unique_ptr remainingReplyEncoder = replyEncoder.moveToUniquePtr();
    if (remainingReplyEncoder)
        sendMessageImpl(makeUniqueRef<Encoder>(MessageName::CancelSyncMessageReply, decoder.syncRequestID().toUInt64()), { });
}

void Connection::dispatchDidReceiveInvalidMessage(MessageName messageName, const Vector<uint32_t>& indicesOfObjectsFailingDecoding)
{
    dispatchToClient([protectedThis = Ref { *this }, messageName, indicesOfObjectsFailingDecoding] {
        if (!protectedThis->isValid())
            return;
        protect(protectedThis->client())->didReceiveInvalidMessage(protectedThis, messageName, indicesOfObjectsFailingDecoding);
    });
}

void Connection::close()
{
    // The connection is now invalid. Set here, and not on the connection queue, so that the users of the
    // connection on all threads see it at once.
    m_isValid = false;
    if (m_connectionQueue->isCurrent()) {
        connectionDidClose();
        return;
    }
    m_connectionQueue->dispatch([protectedThis = Ref { *this }] {
        protectedThis->connectionDidClose();
    });
}

void Connection::dispatchDidCloseAndInvalidate()
{
    dispatchToClient([protectedThis = Ref { *this }] {
        // If the connection has been explicitly invalidated before dispatchConnectionDidClose was called,
        // then the connection client will be nullptr here.
        RefPtr client = protectedThis->m_client.get();
        if (!client)
            return;
        client->didClose(protectedThis);
        protectedThis->invalidate();
    });
}

size_t Connection::pendingMessageCountForTesting() const
{
    // Note: current testing does not need to inspect the sync message state.
    Locker lock { m_incomingMessagesLock };
    return m_incomingMessages.size();
}

void Connection::dispatchOnReceiveQueueForTesting(Function<void()>&& completionHandler)
{
    m_connectionQueue->dispatch(WTF::move(completionHandler));
}

void Connection::didFailToSendSyncMessage(Error)
{
    if (!m_shouldExitOnSyncMessageSendFailure)
        return;

    exitProcess(0);
}

void Connection::enqueueIncomingMessage(UniqueRef<Decoder> incomingMessage)
{
    m_incomingMessagesLock.assertIsOwner();
    {
#if PLATFORM(COCOA)
        if (m_didRequestProcessTermination)
            return;

        if (isIncomingMessagesThrottlingEnabled() && m_incomingMessages.size() >= maxPendingIncomingMessagesKillingThreshold) {
            m_didRequestProcessTermination = true;
            dispatchToClientWithIncomingMessagesLock([protectedThis = Ref { *this }] {
                RefPtr client = protectedThis->m_client.get();
                if (!client)
                    return;
                client->requestRemoteProcessTermination();
                RELEASE_LOG_FAULT(IPC, "%p - Connection::enqueueIncomingMessage: Over %zu incoming messages have been queued without the main thread processing them, terminating the remote process as it seems to be misbehaving", protectedThis.ptr(), maxPendingIncomingMessagesKillingThreshold);
                Locker lock { protectedThis->m_incomingMessagesLock };
                protectedThis->m_incomingMessages.clear();
            });
            return;
        }
#endif

        m_incomingMessages.append(WTF::move(incomingMessage));

        if (isIncomingMessagesThrottlingEnabled() && m_incomingMessages.size() != 1)
            return;
    }

    if (!m_syncState)
        return;
    if (isIncomingMessagesThrottlingEnabled()) {
        dispatchIncomingMessageWork([protectedThis = Ref { *this }] {
            protectedThis->dispatchIncomingMessages();
        });
    } else {
        dispatchIncomingMessageWork([protectedThis = Ref { *this }] {
            protectedThis->dispatchOneIncomingMessage();
        });
    }
}

void Connection::dispatchIncomingMessageWork(Function<void()>&& function)
{
    // Only defer dispatches to the main run loop, because it is the only dispatcher that is never
    // destroyed. See dispatcher().
    if (m_deferredMainRunLoopDispatcher && m_dispatcherIsMainRunLoop)
        m_deferredMainRunLoopDispatcher->dispatch(WTF::move(function));
    else
        dispatcher()->dispatch(WTF::move(function));
}

void Connection::dispatchMessage(Decoder& decoder)
{
    assertIsOnDispatcher();
    RefPtr client = m_client.get();
    RELEASE_ASSERT(client);
    if (decoder.isAsyncReplyMessage()) {
        auto handler = takeAsyncReplyHandler(AtomicObjectIdentifier<AsyncReplyIDType>(decoder.destinationID()));
        if (!handler) {
            markCurrentlyDispatchedMessageAsInvalid("Failed to get reply handler for message"_s);
#if ENABLE(IPC_TESTING_API)
            if (m_ignoreInvalidMessageForTesting)
                return;
#endif
            ASSERT_NOT_REACHED();
            return;
        }
        handler(this, &decoder);
        return;
    }

    if (decoder.messageName() == MessageName::CancelAsyncReply) {
        if (auto handler = takeAsyncReplyHandler(AtomicObjectIdentifier<AsyncReplyIDType>(decoder.destinationID())))
            handler(this, nullptr);
        return;
    }

#if ENABLE(IPC_TESTING_API)
    if (isMainRunLoop()) {
        bool hasDeadObservers = false;
        for (WeakPtr observerWeakPtr : borrow(m_messageObservers)) {
            if (RefPtr observer = observerWeakPtr.get())
                observer->didReceiveMessage(decoder);
            else
                hasDeadObservers = true;
        }
        if (hasDeadObservers)
            m_messageObservers.removeAllMatching([](auto& observer) { return !observer; });
    }
#endif

    client->didReceiveMessage(*this, decoder);

    if (decoder.isAsyncWithReplyMessage() && !decoder.wasHandled())
        sendAsyncReplyCancel(decoder.asyncReplyID());

#if ENABLE(IPC_TESTING_API)
    // If we haven't registered an error yet, check whether we found one
    // when decoding. It's possible we failed before we reached the message
    // receiver.
    if (!hasErrorString() && decoder.hasErrorString())
        setErrorString(decoder.takeErrorString());
#endif
}

void Connection::dispatchMessage(UniqueRef<Decoder> message, std::optional<MessageIdentifier> syncStateIdentifier)
{
    if (!m_syncState)
        return;
    assertIsOnDispatcher();
    {
        // FIXME: The matches here come from
        // m_messagesToDispatchWhileWaitingForSyncReply. This causes message
        // reordering, because some of the messages go to
        // SyncState::m_messagesToDispatchWhileWaitingForSyncReply while others
        // go to Connection::m_incomingMessages. Should be fixed by adding all
        // messages to one list.
        Locker incomingMessagesLocker { m_incomingMessagesLock };
        if (auto* receiveQueue = m_receiveQueues.get(message.get())) {
            receiveQueue->enqueueMessage(*this, WTF::move(message));
            return;
        }
    }

    if (m_isWaitingForMessage) [[unlikely]]
        dispatchWaitedForMessageBefore(message.get(), syncStateIdentifier);

    if (message->shouldUseFullySynchronousModeForTesting()) {
        if (!m_fullySynchronousModeIsAllowedForTesting) {
#if ENABLE(IPC_TESTING_API)
            if (m_ignoreInvalidMessageForTesting)
                return;
#endif
            protect(client())->didReceiveInvalidMessage(*this, message->messageName(), message->indicesOfObjectsFailingDecoding());
            return;
        }
        m_inDispatchMessageMarkedToUseFullySynchronousModeForTesting++;
    }

    bool isDispatchingMessageWhileWaitingForSyncReply = (message->shouldDispatchMessageWhenWaitingForSyncReply() == ShouldDispatchWhenWaitingForSyncReply::Yes)
        || (message->shouldDispatchMessageWhenWaitingForSyncReply() == ShouldDispatchWhenWaitingForSyncReply::YesDuringUnboundedIPC && UnboundedSynchronousIPCScope::hasOngoingUnboundedSyncIPC());

    if (isDispatchingMessageWhileWaitingForSyncReply)
        m_inDispatchMessageMarkedDispatchWhenWaitingForSyncReplyCount++;

    bool didReceiveInvalidMessage = false;
    {
        MessageDispatchScope dispatchScope { *this };

        messageLog().add(message->messageName());

        if (message->isSyncMessage())
            dispatchSyncMessage(message.get());
        else
            dispatchMessage(message.get());

        didReceiveInvalidMessage = dispatchScope.didReceiveInvalidMessage() || !message->isValid();
    }

    // FIXME: For synchronous messages, we should not decrement the counter until we send a response.
    // Otherwise, we would deadlock if processing the message results in a sync message back after we exit this function.
    if (isDispatchingMessageWhileWaitingForSyncReply)
        m_inDispatchMessageMarkedDispatchWhenWaitingForSyncReplyCount--;

    if (message->shouldUseFullySynchronousModeForTesting())
        m_inDispatchMessageMarkedToUseFullySynchronousModeForTesting--;

#if ENABLE(IPC_TESTING_API)
    if (m_ignoreInvalidMessageForTesting)
        return;
#endif
    if (didReceiveInvalidMessage && isValid())
        protect(client())->didReceiveInvalidMessage(*this, message->messageName(), message->indicesOfObjectsFailingDecoding());
}

// Dispatch a message already handed to an enclosing `waitForMessage()` before any message that arrived after it.
void Connection::dispatchWaitedForMessageBefore(const Decoder& message, std::optional<MessageIdentifier> syncStateIdentifier)
{
    std::unique_ptr<Decoder> waitedForMessage;
    {
        Locker waitForMessageLocker { m_waitForMessageLock };
        if (!m_waitingForMessage || m_waitingForMessage->wasDispatched)
            return;

        if (!m_waitingForMessage->decoder) {
            Locker incomingMessagesLocker { m_incomingMessagesLock };
            m_waitingForMessage->wasDispatched = isWaitedForMessage(*m_waitingForMessage, message);
            return;
        }

        if (syncStateIdentifier && *syncStateIdentifier < *m_waitingForMessage->decoderIdentifier)
            return;

        waitedForMessage = WTF::move(m_waitingForMessage->decoder);
        m_waitingForMessage->wasDispatched = true;
    }

    dispatchMessage(makeUniqueRefFromNonNullUniquePtr(WTF::move(waitedForMessage)));
}

size_t Connection::numberOfMessagesToProcess(size_t totalMessages)
{
    // Never dispatch more than 600 messages without returning to the run loop, we can go as low as 60 with maximum throttling level.
    static const size_t maxIncomingMessagesDispatchingBatchSize { 600 };
    static const uint8_t maxThrottlingLevel = 9;

    size_t batchSize = maxIncomingMessagesDispatchingBatchSize / (*m_incomingMessagesThrottlingLevel + 1);

    if (totalMessages > maxIncomingMessagesDispatchingBatchSize)
        m_incomingMessagesThrottlingLevel = std::min<uint8_t>(*m_incomingMessagesThrottlingLevel + 1u, maxThrottlingLevel);
    else if (*m_incomingMessagesThrottlingLevel)
        --*m_incomingMessagesThrottlingLevel;

    return std::min(totalMessages, batchSize);
}

Ref<SerialFunctionDispatcher> Connection::dispatcher()
{
    RefPtr syncState = m_syncState;
    RELEASE_ASSERT(syncState);
    RefPtr dispatcher = syncState->dispatcher();
    RELEASE_ASSERT(dispatcher);

    // Our syncState is specific to the SerialFunctionDispatcher we have been
    // bound to during open(), so we can retrieve the SerialFunctionDispatcher
    // from it (rather than storing another pointer on this class).
    return dispatcher.releaseNonNull();
}

void Connection::assertIsOnDispatcher()
{
    RELEASE_ASSERT(m_syncState);
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
    assertIsCurrent(protect(m_syncState)->dispatcher());
#endif
}

void Connection::dispatchOneIncomingMessage()
{
    std::unique_ptr<Decoder> message;
    {
        Locker locker { m_incomingMessagesLock };
        if (m_incomingMessages.isEmpty())
            return;

        message = m_incomingMessages.takeFirst().moveToUniquePtr();
    }

    dispatchMessage(makeUniqueRefFromNonNullUniquePtr(WTF::move(message)));
}

void Connection::dispatchSyncStateMessages()
{
    if (RefPtr syncState = m_syncState) {
        assertIsOnDispatcher();
        syncState->dispatchMessagesAndResetDidScheduleDispatchMessagesForConnection(*this);
    }
}

void Connection::dispatchIncomingMessages()
{
    if (!isValid())
        return;

    std::unique_ptr<Decoder> message;
    RefPtr<SerialFunctionDispatcher> dispatcherToReschedule;

    size_t messagesToProcess = 0;
    {
        Locker locker { m_incomingMessagesLock };
        if (m_incomingMessages.isEmpty())
            return;

        message = m_incomingMessages.takeFirst().moveToUniquePtr();

        // Incoming messages may get adding to the queue by the IPC thread while we're dispatching the messages below.
        // To make sure dispatchIncomingMessages() yields, we only ever process messages that were in the queue when
        // dispatchIncomingMessages() was called. Additionally, the message throttling may further cap the number of
        // messages to process to make sure we give the main run loop a chance to process other events.
        messagesToProcess = numberOfMessagesToProcess(m_incomingMessages.size());
        if (messagesToProcess < m_incomingMessages.size()) {
            RELEASE_LOG_ERROR(IPC, "%p - Connection::dispatchIncomingMessages: IPC throttling was triggered (has %zu pending incoming messages, will only process %zu before yielding)", this, m_incomingMessages.size(), messagesToProcess);
            RELEASE_LOG_ERROR(IPC, "%p - Connection::dispatchIncomingMessages: first IPC message in queue is %" PUBLIC_LOG_STRING " (%u)", this, description(message->messageName()), static_cast<unsigned>(message->messageName()));
        }

        // Re-schedule ourselves *before* we dispatch the messages because we want to process follow-up messages if the client
        // spins a nested run loop while we're dispatching a message. Note that this means we can re-enter this method.
        if (!m_incomingMessages.isEmpty())
            dispatcherToReschedule = dispatcher();
    }

    // Re-dispatch after releasing m_incomingMessagesLock, so that the connection work queue
    // doesn't wait for the lock while we wake the run loop.
    if (dispatcherToReschedule) {
        dispatcherToReschedule->dispatch([protectedThis = Ref { *this }] {
            protectedThis->dispatchIncomingMessages();
        });
    }

    dispatchMessage(makeUniqueRefFromNonNullUniquePtr(WTF::move(message)));

    for (size_t i = 1; i < messagesToProcess; ++i) {
        {
            Locker locker { m_incomingMessagesLock };
            if (m_incomingMessages.isEmpty())
                return;

            message = m_incomingMessages.takeFirst().moveToUniquePtr();
        }
        dispatchMessage(makeUniqueRefFromNonNullUniquePtr(WTF::move(message)));
    }
}

void Connection::addAsyncReplyHandler(AsyncReplyHandler&& handler)
{
    Locker locker { m_incomingMessagesLock };
    bool isNewEntry = m_asyncReplyHandlers.add(*handler.replyID, AsyncReplyHandlerEntry { WTF::move(handler.completionHandler), handler.replyCanDispatchOutOfOrder }).isNewEntry;
    ASSERT_UNUSED(isNewEntry, isNewEntry);
}

void Connection::addAsyncReplyHandlerWithDispatcher(AsyncReplyHandlerWithDispatcher&& handler)
{
    Locker locker { m_incomingMessagesLock };
    bool isNewEntry = m_asyncReplyHandlerWithDispatchers.add(*handler.replyID, WTF::move(handler.completionHandler)).isNewEntry;
    ASSERT_UNUSED(isNewEntry, isNewEntry);
}

void Connection::cancelAsyncReplyHandlers()
{
    AsyncReplyHandlerMap map;
    AsyncReplyHandlerWithDispatcherMap mapDispatcher;
    {
        Locker locker { m_incomingMessagesLock };
        map.swap(m_asyncReplyHandlers);
        mapDispatcher.swap(m_asyncReplyHandlerWithDispatchers);
    }
    cancelAsyncReplyHandlers(WTF::move(map), WTF::move(mapDispatcher));
}

void Connection::cancelAsyncReplyHandlers(AsyncReplyHandlerMap&& map, AsyncReplyHandlerWithDispatcherMap&& mapDispatcher)
{
    for (auto& handler : borrow(map).values()) {
        if (handler.completionHandler)
            handler.completionHandler(nullptr, nullptr);
    }

    for (auto& handlerWithDispatcher : borrow(mapDispatcher).values()) {
        if (handlerWithDispatcher)
            handlerWithDispatcher(nullptr, nullptr);
    }
}

CompletionHandler<void(Connection*, Decoder*)> Connection::takeAsyncReplyHandler(AsyncReplyID replyID)
{
    Locker locker { m_incomingMessagesLock };
    return m_asyncReplyHandlers.take(replyID).completionHandler;
}

bool Connection::isAsyncReplyHandlerWithDispatcher(AsyncReplyID replyID)
{
    Locker locker { m_incomingMessagesLock };
    return m_asyncReplyHandlerWithDispatchers.contains(replyID);
}

CompletionHandler<void(Connection*, std::unique_ptr<Decoder>&&)> Connection::takeAsyncReplyHandlerWithDispatcher(AsyncReplyID replyID)
{
    Locker locker { m_incomingMessagesLock };
    return takeAsyncReplyHandlerWithDispatcherWithLockHeld(replyID);
}

CompletionHandler<void(Connection*, std::unique_ptr<Decoder>&&)> Connection::takeAsyncReplyHandlerWithDispatcherWithLockHeld(AsyncReplyID replyID)
{
    assertIsHeld(m_incomingMessagesLock);
    return m_asyncReplyHandlerWithDispatchers.take(replyID);
}

void Connection::wakeUpRunLoop()
{
    if (!isValid())
        return;
    if (m_dispatcherIsMainRunLoop)
        RunLoop::mainSingleton().wakeUp();
}

template<typename F>
void Connection::dispatchToClient(F&& clientRunLoopTask)
{
    Locker lock { m_incomingMessagesLock };
    dispatchToClientWithIncomingMessagesLock(std::forward<F>(clientRunLoopTask));
}

template<typename F>
void Connection::dispatchToClientWithIncomingMessagesLock(F&& clientRunLoopTask)
{
    if (!m_syncState)
        return;
    dispatcher()->dispatch(WTF::move(clientRunLoopTask));
}

#if !USE(UNIX_DOMAIN_SOCKETS) && !OS(DARWIN) && !OS(WINDOWS)
std::optional<Connection::ConnectionIdentifierPair> Connection::createConnectionIdentifierPair()
{
    notImplemented();
    return std::nullopt;
}
#endif

ASCIILiteral errorAsString(Error error)
{
    switch (error) {
    case Error::NoError: return "NoError"_s;
    case Error::InvalidConnection: return "InvalidConnection"_s;
    case Error::NoConnectionForIdentifier: return "NoConnectionForIdentifier"_s;
    case Error::NoMessageSenderConnection: return "NoMessageSenderConnection"_s;
    case Error::Timeout: return "Timeout"_s;
    case Error::Unspecified: return "Unspecified"_s;
    case Error::MultipleWaitingClients: return "MultipleWaitingClients"_s;
    case Error::AttemptingToWaitOnClosedConnection: return "AttemptingToWaitOnClosedConnection"_s;
    case Error::WaitingOnAlreadyDispatchedMessage: return "WaitingOnAlreadyDispatchedMessage"_s;
    case Error::AttemptingToWaitInsideSyncMessageHandling: return "AttemptingToWaitInsideSyncMessageHandling"_s;
    case Error::SyncMessageInterruptedWait: return "SyncMessageInterruptedWait"_s;
    case Error::SyncMessageCancelled: return "SyncMessageCancelled"_s;
    case Error::AsyncReplyCancelled: return "AsyncReplyCancelled"_s;
    case Error::CantWaitForSyncReplies: return "CantWaitForSyncReplies"_s;
    case Error::FailedToEncodeMessageArguments: return "FailedToEncodeMessageArguments"_s;
    case Error::FailedToDecodeReplyArguments: return "FailedToDecodeReplyArguments"_s;
    case Error::FailedToFindReplyHandler: return "FailedToFindReplyHandler"_s;
    case Error::FailedToAcquireBufferSpan: return "FailedToAcquireBufferSpan"_s;
    case Error::FailedToAcquireReplyBufferSpan: return "FailedToAcquireReplyBufferSpan"_s;
    case Error::StreamConnectionEncodingError: return "StreamConnectionEncodingError"_s;
    }

    return ""_s;
}

static bool s_shouldCrashOnMessageCheckFailure { false };

bool Connection::shouldCrashOnMessageCheckFailure()
{
    return s_shouldCrashOnMessageCheckFailure;
}

void Connection::setShouldCrashOnMessageCheckFailure(bool shouldCrash)
{
    s_shouldCrashOnMessageCheckFailure = shouldCrash;
}

void Connection::logFailedMessageCheck(const String& reason, const String& function, const String& file, unsigned line)
{
    RELEASE_LOG_FAULT_WITH_PAYLOAD(IPC, "%s %u: Invalid message dispatched %s: %s", file, line, function, reason);
    CRASH_IF_TESTING
}

} // namespace IPC

#if ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
// Workaround for rdar://188816334
template void WTF::ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<IPC::Connection, WTF::DestructionThread::MainRunLoop>::operator delete(void*);
#endif
