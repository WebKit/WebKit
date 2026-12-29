/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#include "ArgumentCoders.h"
#include "IPCTestUtilities.h"
#include "StreamClientConnection.h"
#include "StreamConnectionWorkQueue.h"
#include "StreamServerConnection.h"
#include "Helpers/Test.h"
#include "Helpers/Utilities.h"
#include "ThreadSafeObjectHeap.h"
#include <atomic>
#include <optional>
#include <wtf/Lock.h>
#include <wtf/Scope.h>
#include <wtf/Threading.h>
#include <wtf/threads/BinarySemaphore.h>

#if PLATFORM(COCOA)
#include <wtf/MachSendRight.h>
#endif

namespace TestWebKitAPI {

namespace {
// Default timeout must be long enough that taxed system still is likely to not get false negatives.
static constexpr Seconds defaultTimeout = 100_s;
static constexpr unsigned defaultBufferSizeLog2 = 8;


enum TestObjectIdentifierTag { };
using TestObjectIdentifier = ObjectIdentifier<TestObjectIdentifierTag>;

struct MessageInfo {
    IPC::MessageName messageName;
    uint64_t destinationID;
};

struct MockStreamTestMessage1 {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = true;
    static constexpr bool isStreamBatched = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    template<typename Encoder> void encode(Encoder&) { }
};

struct MockStreamTestMessageBatched {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = true;
    static constexpr bool isStreamBatched = true;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    template<typename Encoder> void encode(Encoder&) { }
};

struct MockStreamTestMessageNotStreamEncodable {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    explicit MockStreamTestMessageNotStreamEncodable(IPC::Semaphore&& s)
        : semaphore(WTF::move(s))
    {
    }
    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << WTF::move(semaphore);
    }

    IPC::Semaphore semaphore;
};

struct MockStreamTestMessageWithAsyncReply1 {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = true;
    static constexpr bool isStreamBatched = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_AsyncPing; }
    // Just using IPCStreamTester_AsyncPingReply as something that is async message name.
    static constexpr IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::IPCStreamTester_AsyncPingReply; }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << contents;
    }

    using ReplyArguments = std::tuple<uint64_t>;
    MockStreamTestMessageWithAsyncReply1(uint64_t contents)
        : contents(contents)
    {
    }
    uint64_t contents;
};

struct MockStreamTestMessageWithAsyncReplyNotStreamEncodable {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = false;
    static constexpr bool replyCanDispatchOutOfOrder = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_AsyncPing; }
    static constexpr IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::IPCStreamTester_AsyncPingReply; }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << contents;
    }

    using ReplyArguments = std::tuple<uint64_t>;
    MockStreamTestMessageWithAsyncReplyNotStreamEncodable(uint64_t contents)
        : contents(contents)
    {
    }
    uint64_t contents;
};

struct MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder : MockStreamTestMessageWithAsyncReply1 {
    using MockStreamTestMessageWithAsyncReply1::MockStreamTestMessageWithAsyncReply1;
    static constexpr bool replyCanDispatchOutOfOrder = true;
};

struct MockStreamTestMessageWithAsyncReplyNotStreamEncodableCanDispatchOutOfOrder : MockStreamTestMessageWithAsyncReplyNotStreamEncodable {
    using MockStreamTestMessageWithAsyncReplyNotStreamEncodable::MockStreamTestMessageWithAsyncReplyNotStreamEncodable;
    static constexpr bool replyCanDispatchOutOfOrder = true;
};

class MockSyncMessage {
public:
    using Arguments = std::tuple<uint32_t>;
    static IPC::MessageName name() { return IPC::MessageName::IPCStreamTester_SyncMessage; }
    static constexpr bool isSync = true;
    static constexpr bool isStreamEncodable = true;
    static constexpr bool isReplyStreamEncodable = true;
    using ReplyArguments = std::tuple<uint32_t>;
    using Reply = CompletionHandler<void(uint32_t)>;
    explicit MockSyncMessage(uint32_t value)
        : m_arguments(value)
    {
    }
    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_arguments;
    }
private:
    std::tuple<uint32_t> m_arguments;
};

#if ENABLE(IPC_TESTING_API)
class MockSyncMessageNotStreamEncodableBoth {
public:
    using Arguments = std::tuple<uint32_t>;
    static IPC::MessageName name() { return IPC::MessageName::IPCStreamTester_SyncMessageNotStreamEncodableBoth; }
    static constexpr bool isSync = true;
    static constexpr bool isStreamEncodable = false;
    static constexpr bool isReplyStreamEncodable = false;
    using ReplyArguments = std::tuple<uint32_t>;
    using Reply = CompletionHandler<void(uint32_t)>;
    explicit MockSyncMessageNotStreamEncodableBoth(uint32_t value)
        : m_arguments(value)
    {
    }
    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_arguments;
    }
private:
    std::tuple<uint32_t> m_arguments;
};
#endif

class MockSyncMessageNotStreamEncodableReply {
public:
    using Arguments = std::tuple<uint32_t>;
    static IPC::MessageName name() { return IPC::MessageName::IPCStreamTester_SyncMessageNotStreamEncodableReply; }
    static constexpr bool isSync = true;
    static constexpr bool isStreamEncodable = true;
    static constexpr bool isReplyStreamEncodable = false;
    using ReplyArguments = std::tuple<uint32_t>;
    using Reply = CompletionHandler<void(uint32_t)>;
    explicit MockSyncMessageNotStreamEncodableReply(uint32_t value)
        : m_arguments(value)
    {
    }
    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << m_arguments;
    }
private:
    std::tuple<uint32_t> m_arguments;
};

using MockStreamClientConnectionClient = MockConnectionClient;

class MockStreamServerConnectionClient final : public IPC::StreamServerConnection::Client, public WaitForMessageMixin {
    WTF_MAKE_TZONE_ALLOCATED(MockStreamServerConnectionClient);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MockStreamServerConnectionClient);

public:
    static Ref<MockStreamServerConnectionClient> create() { return adoptRef(*new MockStreamServerConnectionClient()); }

    // Handler returns false if the message should be just recorded.
    void setAsyncMessageHandler(Function<bool(IPC::StreamServerConnection&, IPC::Decoder&)>&& handler)
    {
        m_asyncMessageHandler = WTF::move(handler);
    }

    // Handler returns false if the message should be just recorded.
    void setSyncMessageHandler(Function<bool(IPC::StreamServerConnection&, IPC::Decoder&)>&& handler)
    {
        m_syncMessageHandler = WTF::move(handler);
    }
    // Handler returns false if the message should be just recorded.
    void setInvalidMessageHandler(Function<bool(IPC::StreamServerConnection&, IPC::MessageName, const Vector<uint32_t>&)>&& handler)
    {
        m_invalidMessageHandler = WTF::move(handler);
    }

    unsigned didRunOutOfMessagesCount() const { return m_didRunOutOfMessagesCount; }

private:
    MockStreamServerConnectionClient() = default;

    // IPC::StreamServerConnection::Client overrides.
    void didReceiveStreamMessage(IPC::StreamServerConnection& connection, IPC::Decoder& decoder) final
    {
        if (decoder.isSyncMessage()) {
            if (m_syncMessageHandler && m_syncMessageHandler(connection, decoder))
                return;
            return;
        }
        if (m_asyncMessageHandler && m_asyncMessageHandler(connection, decoder))
            return;
        addMessage(decoder);
    }

    void didReceiveInvalidMessage(IPC::StreamServerConnection& connection, IPC::MessageName messageName, const Vector<uint32_t>& indicesOfObjectsFailingDecoding) final
    {
        if (m_invalidMessageHandler && m_invalidMessageHandler(connection, messageName, indicesOfObjectsFailingDecoding))
            return;
        addInvalidMessage(messageName, indicesOfObjectsFailingDecoding);
    }

    void didRunOutOfMessages() final
    {
        ++m_didRunOutOfMessagesCount;
    }

    std::atomic<unsigned> m_didRunOutOfMessagesCount { 0 };
    Function<bool(IPC::StreamServerConnection&, IPC::Decoder&)> m_asyncMessageHandler;
    Function<bool(IPC::StreamServerConnection&, IPC::Decoder&)> m_syncMessageHandler;
    Function<bool(IPC::StreamServerConnection&, IPC::MessageName, const Vector<uint32_t>&)> m_invalidMessageHandler;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(MockStreamServerConnectionClient);

class StreamConnectionTestBase {
public:
    void setupBase()
    {
        WTF::initializeMainThread();
        m_serverQueue = IPC::StreamConnectionWorkQueue::create("StreamConnectionTestBase work queue"_s);
    }

    void teardownBase()
    {
        m_serverQueue->stopAndWaitForCompletion();
    }

    auto localReferenceBarrier()
    {
        return makeScopeExit([this] {
            BinarySemaphore workQueueWait;
            serverQueue().dispatch([&] {
                workQueueWait.signal();
            });
            workQueueWait.wait();
        });
    }

    IPC::StreamConnectionWorkQueue& serverQueue()
    {
        return *m_serverQueue;
    }

protected:
    RefPtr<IPC::StreamConnectionWorkQueue> m_serverQueue;
};

class StreamConnectionTest : public ::testing::Test, public StreamConnectionTestBase {
public:
    void SetUp() override
    {
        setupBase();
    }

    void TearDown() override
    {
        teardownBase();
    }
};

TEST_F(StreamConnectionTest, OpenConnections)
{
    auto connectionPair = IPC::StreamClientConnection::create(defaultBufferSizeLog2, defaultTimeout);
    ASSERT_TRUE(!!connectionPair);
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    auto serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { }).releaseNonNull();
    auto cleanup = localReferenceBarrier();
    Ref mockClientReceiver = MockStreamClientConnectionClient::create();
    clientConnection->open(mockClientReceiver);
    serverQueue().dispatch([this, serverConnection, mockClientReceiver] {
        assertIsCurrent(serverQueue());
        Ref<MockStreamServerConnectionClient> mockServerReceiver = MockStreamServerConnectionClient::create();
        serverConnection->open(mockServerReceiver, serverQueue());
        serverConnection->invalidate();
    });
    mockClientReceiver->waitForDidClose(defaultTimeout);
    clientConnection->invalidate();
}

// close() closes the connection as if the server had closed it, from any thread. The client gets didClose().
TEST_F(StreamConnectionTest, CloseFromOtherThreadDeliversDidClose)
{
    auto connectionPair = IPC::StreamClientConnection::create(defaultBufferSizeLog2, defaultTimeout);
    ASSERT_TRUE(!!connectionPair);
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    auto serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { }).releaseNonNull();
    // The server receiver must outlive the invalidate() of the server connection, which the barrier of cleanup waits for.
    Ref mockServerReceiver = MockStreamServerConnectionClient::create();
    auto cleanup = localReferenceBarrier();
    Ref mockClientReceiver = MockStreamClientConnectionClient::create();
    clientConnection->open(mockClientReceiver);
    serverQueue().dispatch([this, serverConnection, mockServerReceiver] {
        assertIsCurrent(serverQueue());
        serverConnection->open(mockServerReceiver, serverQueue());
    });
    Thread::create("CloseFromOtherThread"_s, [clientConnection = Ref { clientConnection }] {
        clientConnection->close();
        EXPECT_FALSE(clientConnection->connectionForTesting().isValid());
    })->waitForCompletion();
    EXPECT_TRUE(mockClientReceiver->gotDidClose() || mockClientReceiver->waitForDidClose(defaultTimeout));
    clientConnection->invalidate();
    serverQueue().dispatch([this, serverConnection] {
        assertIsCurrent(serverQueue());
        serverConnection->invalidate();
    });
}

TEST_F(StreamConnectionTest, InvalidateUnopened)
{
    auto connectionPair = IPC::StreamClientConnection::create(defaultBufferSizeLog2, defaultTimeout);
    ASSERT_TRUE(!!connectionPair);
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    auto serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { }).releaseNonNull();
    auto cleanup = localReferenceBarrier();
    serverQueue().dispatch([this, serverConnection] {
        assertIsCurrent(serverQueue());
        serverConnection->invalidate();
    });
    clientConnection->invalidate();
}

// The server is never opened, so nothing frees buffer space. Once the buffer of the closed connection is
// full, sending fails at once instead of waiting for the timeout.
TEST_F(StreamConnectionTest, SendToFullBufferOfInvalidConnectionIsInvalidConnection)
{
    auto connectionPair = IPC::StreamClientConnection::create(defaultBufferSizeLog2, defaultTimeout);
    ASSERT_TRUE(!!connectionPair);
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    auto serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { }).releaseNonNull();
    auto cleanup = localReferenceBarrier();
    Ref mockClientReceiver = MockStreamClientConnectionClient::create();
    clientConnection->open(mockClientReceiver);
    clientConnection->invalidate();

    // Each message takes at least the minimum message size of 16 bytes, so this is more than fits.
    const unsigned maxMessageCount = 2u << (defaultBufferSizeLog2 - 4);
    auto error = IPC::Error::NoError;
    unsigned messageCount = 0;
    for (; messageCount < maxMessageCount && error == IPC::Error::NoError; ++messageCount)
        error = clientConnection->send(MockStreamTestMessage1 { }, ObjectIdentifier<TestObjectIdentifierTag>(77));
    EXPECT_EQ(IPC::Error::InvalidConnection, error);
    EXPECT_LT(messageCount, maxMessageCount);

    serverQueue().dispatch([this, serverConnection] {
        assertIsCurrent(serverQueue());
        serverConnection->invalidate();
    });
}

struct MockStreamTestMessageBlockingEncode {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = true;
    static constexpr bool isStreamBatched = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    template<typename Encoder> void encode(Encoder&)
    {
        didStartEncoding.signal();
        finishEncoding.wait();
    }
    BinarySemaphore& didStartEncoding;
    BinarySemaphore& finishEncoding;
};

TEST_F(StreamConnectionTest, DidRunOutOfMessagesNotSentForLoneDestinationIDOnInvalidate)
{
    auto connectionPair = IPC::StreamClientConnection::create(17, defaultTimeout);
    ASSERT_TRUE(!!connectionPair);
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    RefPtr serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { });
    Ref mockClientReceiver = MockStreamClientConnectionClient::create();
    clientConnection->open(mockClientReceiver);
    Ref mockServerReceiver = MockStreamServerConnectionClient::create();
    auto destination = ObjectIdentifier<TestObjectIdentifierTag>(77);
    auto otherDestination = ObjectIdentifier<TestObjectIdentifierTag>(78);
    serverQueue().dispatch([&] {
        serverConnection->open(mockServerReceiver, serverQueue());
        serverConnection->startReceivingMessages(mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), destination.toUInt64());
    });
    localReferenceBarrier();
    EXPECT_EQ(clientConnection->send(MockStreamTestMessage1 { }, destination), IPC::Error::NoError);
    mockServerReceiver->waitForMessage(defaultTimeout);
    EXPECT_TRUE(Util::waitFor([&] {
        return mockServerReceiver->didRunOutOfMessagesCount() == 1;
    }));

    BinarySemaphore destinationIDWritten;
    BinarySemaphore didInvalidate;
    serverQueue().dispatch([&] {
        destinationIDWritten.wait();
        serverConnection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), destination.toUInt64());
        serverConnection->invalidate();
        didInvalidate.signal();
    });
    BinarySemaphore didStartEncoding;
    BinarySemaphore finishEncoding;
    RefPtr sender = Thread::create("sender"_s, [&] {
        clientConnection->send(MockStreamTestMessageBlockingEncode { didStartEncoding, finishEncoding }, otherDestination);
    });
    didStartEncoding.wait();
    destinationIDWritten.signal();
    didInvalidate.wait();
    localReferenceBarrier();
    EXPECT_EQ(mockServerReceiver->didRunOutOfMessagesCount(), 1u);
    finishEncoding.signal();
    sender->waitForCompletion();
    clientConnection->invalidate();
}

TEST_F(StreamConnectionTest, DidRunOutOfMessagesNotSentForLoneDestinationID)
{
    auto connectionPair = IPC::StreamClientConnection::create(17, defaultTimeout);
    ASSERT_TRUE(!!connectionPair);
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    RefPtr serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { });
    Ref mockClientReceiver = MockStreamClientConnectionClient::create();
    clientConnection->open(mockClientReceiver);
    Ref mockServerReceiver = MockStreamServerConnectionClient::create();
    auto destination = ObjectIdentifier<TestObjectIdentifierTag>(77);
    auto otherDestination = ObjectIdentifier<TestObjectIdentifierTag>(78);
    serverQueue().dispatch([&] {
        serverConnection->open(mockServerReceiver, serverQueue());
        serverConnection->startReceivingMessages(mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), destination.toUInt64());
    });
    localReferenceBarrier();
    EXPECT_EQ(clientConnection->send(MockStreamTestMessage1 { }, destination), IPC::Error::NoError);
    mockServerReceiver->waitForMessage(defaultTimeout);
    EXPECT_TRUE(Util::waitFor([&] {
        return mockServerReceiver->didRunOutOfMessagesCount() == 1;
    }));

    // The pass that runs this function then dispatches the connection with only the destination ID in the buffer.
    BinarySemaphore destinationIDWritten;
    serverQueue().dispatch([&] {
        destinationIDWritten.wait();
    });
    BinarySemaphore didStartEncoding;
    BinarySemaphore finishEncoding;
    RefPtr sender = Thread::create("sender"_s, [&] {
        clientConnection->send(MockStreamTestMessageBlockingEncode { didStartEncoding, finishEncoding }, otherDestination);
    });
    didStartEncoding.wait();
    destinationIDWritten.signal();
    localReferenceBarrier();
    EXPECT_EQ(mockServerReceiver->didRunOutOfMessagesCount(), 1u);

    serverQueue().dispatch([&] {
        serverConnection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), destination.toUInt64());
        serverConnection->invalidate();
    });
    localReferenceBarrier();
    finishEncoding.signal();
    sender->waitForCompletion();
    clientConnection->invalidate();
}

TEST_F(StreamConnectionTest, DidRunOutOfMessagesSentOnceWhenInvalidatedAfterFullPass)
{
    static constexpr unsigned count = 999;
    auto connectionPair = IPC::StreamClientConnection::create(17, defaultTimeout);
    ASSERT_TRUE(!!connectionPair);
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    RefPtr serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { });
    Ref mockClientReceiver = MockStreamClientConnectionClient::create();
    clientConnection->open(mockClientReceiver);
    Ref mockServerReceiver = MockStreamServerConnectionClient::create();
    auto destination = ObjectIdentifier<TestObjectIdentifierTag>(77);
    unsigned received = 0;
    bool invalidated = false;
    mockServerReceiver->setAsyncMessageHandler([&](IPC::StreamServerConnection& connection, IPC::Decoder&) {
        if (++received == count) {
            serverQueue().dispatch([&, connection = Ref { connection }] {
                connection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), destination.toUInt64());
                connection->invalidate();
                invalidated = true;
            });
        }
        return true;
    });
    serverQueue().dispatch([&] {
        serverConnection->open(mockServerReceiver, serverQueue());
        serverConnection->startReceivingMessages(mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), destination.toUInt64());
    });
    localReferenceBarrier();
    BinarySemaphore didBlock;
    BinarySemaphore unblock;
    serverQueue().dispatch([&] {
        didBlock.signal();
        unblock.wait();
    });
    didBlock.wait();
    for (unsigned i = 0; i < count; ++i)
        EXPECT_EQ(clientConnection->send(MockStreamTestMessage1 { }, destination), IPC::Error::NoError);
    unblock.signal();
    EXPECT_TRUE(Util::waitFor([&] {
        return invalidated;
    }));
    localReferenceBarrier();
    EXPECT_EQ(received, count);
    EXPECT_EQ(mockServerReceiver->didRunOutOfMessagesCount(), 1u);
    clientConnection->invalidate();
}

class StreamMessageTest : public ::testing::TestWithParam<std::tuple<unsigned>>, public StreamConnectionTestBase {
public:
    StreamMessageTest()
        : m_mockClientReceiver(MockStreamClientConnectionClient::create())
    {
    }

    unsigned bufferSizeLog2() const
    {
        return std::get<0>(GetParam());
    }

    void SetUp() override
    {
        setupBase();
        auto connectionPair = IPC::StreamClientConnection::create(bufferSizeLog2(), defaultTimeout);
        ASSERT(!!connectionPair);
        auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
        auto serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { }).releaseNonNull();
        m_clientConnection = WTF::move(clientConnection);
        m_clientConnection->open(m_mockClientReceiver);
        m_mockServerReceiver = MockStreamServerConnectionClient::create();
        m_mockServerReceiver->setAsyncMessageHandler([] (IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
            if (decoder.messageName() != MockStreamTestMessageWithAsyncReply1::name())
                return false;
            auto contents = decoder.decode<uint64_t>();
            ASSERT(contents);
            ASSERT(decoder.isValid());
            ASSERT(decoder.isAsyncWithReplyMessage());
            auto asyncReplyID = decoder.asyncReplyID();
            decoder.markHandled();
            connection.sendAsyncReply<MockStreamTestMessageWithAsyncReply1>(asyncReplyID, *contents);
            return true;
        });
        serverQueue().dispatch([this, serverConnection = WTF::move(serverConnection)] () mutable {
            assertIsCurrent(serverQueue());
            m_serverConnection = WTF::move(serverConnection);
            m_serverConnection->open(*m_mockServerReceiver, serverQueue());
            m_serverConnection->startReceivingMessages(*m_mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
        });
        localReferenceBarrier();
    }

    void TearDown() override
    {
        m_clientConnection->invalidate();
        {
            serverQueue().dispatch([&] {
                assertIsCurrent(serverQueue());
                m_serverConnection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
                m_serverConnection->invalidate();
            });
            localReferenceBarrier();
        }
        EXPECT_TRUE(m_mockClientReceiver->checkMessages());
        EXPECT_TRUE(m_mockServerReceiver->checkMessages());
        teardownBase();
    }

protected:
    static TestObjectIdentifier defaultDestinationID()
    {
        return ObjectIdentifier<TestObjectIdentifierTag>(77);
    }

    Ref<MockStreamClientConnectionClient> m_mockClientReceiver;
    RefPtr<IPC::StreamClientConnection> m_clientConnection;
    RefPtr<IPC::StreamConnectionWorkQueue> m_serverQueue;
    RefPtr<IPC::StreamServerConnection> m_serverConnection WTF_GUARDED_BY_CAPABILITY(serverQueue());
    RefPtr<MockStreamServerConnectionClient> m_mockServerReceiver;
};

TEST_P(StreamMessageTest, Send)
{
    auto cleanup = localReferenceBarrier();
    for (uint64_t i = 0u; i < 55u; ++i) {
        auto result = m_clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID());
        EXPECT_EQ(result, IPC::Error::NoError);
    }
    serverQueue().dispatch([&] {
        assertIsCurrent(serverQueue());
        for (uint64_t i = 100u; i < 160u; ++i) {
            auto result = m_serverConnection->send(MockTestMessage1 { }, ObjectIdentifier<TestObjectIdentifierTag>(i));
            EXPECT_EQ(result, IPC::Error::NoError);
        }
    });
    for (uint64_t i = 100u; i < 160u; ++i) {
        auto message = m_mockClientReceiver->waitForMessage(defaultTimeout);
        EXPECT_EQ(message.messageName, MockTestMessage1::name());
        EXPECT_EQ(message.destinationID, i);
    }
    for (uint64_t i = 0u; i < 55u; ++i) {
        auto message = m_mockServerReceiver->waitForMessage(defaultTimeout);
        EXPECT_EQ(message.messageName, MockStreamTestMessage1::name());
        EXPECT_EQ(message.destinationID, defaultDestinationID().toUInt64());
    }
}

TEST_P(StreamMessageTest, SendWithSwitchingDestinationIDs)
{
    auto other = ObjectIdentifier<TestObjectIdentifierTag>(0x1234567891234);
    {
        serverQueue().dispatch([&] {
            assertIsCurrent(serverQueue());
            m_serverConnection->startReceivingMessages(*m_mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), other.toUInt64());
        });
        localReferenceBarrier();
    }
    auto cleanup = makeScopeExit([&] {
        serverQueue().dispatch([&] {
            assertIsCurrent(serverQueue());
            m_serverConnection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), other.toUInt64());
        });
        localReferenceBarrier();
    });

    for (uint64_t i = 0u; i < 777u; ++i) {
        auto result = m_clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID());
        EXPECT_EQ(result, IPC::Error::NoError);
        if (i % 77) {
            result = m_clientConnection->send(MockStreamTestMessage1 { }, other);
            EXPECT_EQ(result, IPC::Error::NoError);
        }
    }
    for (uint64_t i = 0u; i < 777u; ++i) {
        auto message = m_mockServerReceiver->waitForMessage(defaultTimeout);
        EXPECT_EQ(message.messageName, MockStreamTestMessage1::name());
        EXPECT_EQ(message.destinationID, defaultDestinationID().toUInt64());
        if (i % 77) {
            auto message2 = m_mockServerReceiver->waitForMessage(defaultTimeout);
            EXPECT_EQ(message2.messageName, MockStreamTestMessage1::name());
            EXPECT_EQ(message2.destinationID, other.toUInt64());
        }
    }
}

// The server is asleep after setup, so the first batched message starts a batch and nothing wakes the server until the
// batch is flushed. Sending must not wait for buffer space that only the sleeping server can free.
TEST_P(StreamMessageTest, SendBatchedFillsBufferWhileServerIsAsleep)
{
    auto cleanup = localReferenceBarrier();
    m_clientConnection->setMaxBatchSize(std::numeric_limits<unsigned>::max());
    // Each message takes the minimum message size of 16 bytes, so this fills the buffer several times.
    const unsigned messageCount = 4u << (bufferSizeLog2() - 4);
    for (unsigned i = 0u; i < messageCount; ++i)
        ASSERT_EQ(m_clientConnection->send(MockStreamTestMessageBatched { }, defaultDestinationID()), IPC::Error::NoError);
    m_clientConnection->flushBatch();
    for (unsigned i = 0u; i < messageCount; ++i) {
        auto message = m_mockServerReceiver->waitForMessage(defaultTimeout);
        EXPECT_EQ(message.messageName, MockStreamTestMessageBatched::name());
        EXPECT_EQ(message.destinationID, defaultDestinationID().toUInt64());
    }
}

TEST_P(StreamMessageTest, SendAndInvalidate)
{
    const uint64_t messageCount = 2004;
    auto cleanup = localReferenceBarrier();

    for (uint64_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->send(MockStreamTestMessageNotStreamEncodable { IPC::Semaphore { } }, defaultDestinationID());
        EXPECT_EQ(result, IPC::Error::NoError);
    }
    auto flushResult = m_clientConnection->flushSentMessages();
    EXPECT_EQ(flushResult, IPC::Error::NoError);
    m_clientConnection->invalidate();

    for (uint64_t i = 0u; i < messageCount; ++i) {
        auto message = m_mockServerReceiver->waitForMessage(defaultTimeout);
        EXPECT_EQ(message.messageName, MockStreamTestMessageNotStreamEncodable::name());
        EXPECT_EQ(message.destinationID, defaultDestinationID().toUInt64());
    }
}

TEST_P(StreamMessageTest, SendAsyncReply)
{
    auto cleanup = localReferenceBarrier();
    HashSet<uint64_t> replies;
    for (uint64_t i = 100u; i < 155u; ++i) {
        auto result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReply1 { i }, [&, j = i] (uint64_t value) {
            EXPECT_GE(value, 100u) << j;
            replies.add(value);
        }, defaultDestinationID());
        EXPECT_TRUE(!!result);
    }
    while (replies.size() < 55u)
        RunLoop::currentSingleton().cycle();
    for (uint64_t i = 100u; i < 155u; ++i)
        EXPECT_TRUE(replies.contains(i));
}

TEST_P(StreamMessageTest, SendAsyncReplyCancel)
{
    if (bufferSizeLog2() < 10) {
        // The test sends N messages and expects to cancel them all. Thus it will halt the processing
        // of the messages in the receiving side.
        // Skip if not all messages fit to the buffer.
        return;
    }
    std::atomic<bool> waiting = false;
    BinarySemaphore workQueueWait;
    auto cleanup = localReferenceBarrier();
    serverQueue().dispatch([&] {
        waiting = true;
        workQueueWait.wait();
    });
    while (!waiting)
        RunLoop::currentSingleton().cycle();

    HashSet<uint64_t> replies;
    for (uint64_t i = 100u; i < 155u; ++i) {
        auto result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReply1 { i }, [&, j = i] (uint64_t value) {
            EXPECT_EQ(value, 0u) << j; // Cancel handler returns 0 for uint64_t.
            replies.add(j);
        }, defaultDestinationID());
        EXPECT_TRUE(!!result);
    }
    m_clientConnection->invalidate();
    workQueueWait.signal();
    // FIXME: this should be more consistent: the async replies are asynchronous, and they cannot be invoked at the
    // point of invalidate as that is not always guaranteed to be in safe call stack.
    // They should be scheduled during invalidate() and ran from the event loop.
    // EXPECT_EQ(0u, replies.size());

    while (replies.size() < 55u)
        RunLoop::currentSingleton().cycle();
    for (uint64_t i = 100u; i < 155u; ++i)
        EXPECT_TRUE(replies.contains(i));
}

// Tests that unhandled async messages with reply are cancelled, both for messages sent through the stream
// and for messages sent out of stream.
TEST_P(StreamMessageTest, SendAsyncReplyNotHandledIsCancelled)
{
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setAsyncMessageHandler([](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto contents = decoder.decode<uint64_t>();
        ASSERT(contents);
        if (*contents % 2)
            return true; // Unhandled message.
        auto asyncReplyID = decoder.asyncReplyID();
        decoder.markHandled();
        connection.sendAsyncReply<MockStreamTestMessageWithAsyncReply1>(asyncReplyID, *contents);
        return true;
    });
    HashMap<uint64_t, uint64_t> replies;
    for (uint64_t i = 100u; i < 160u; ++i) {
        auto completionHandler = [&, i](uint64_t value) {
            replies.add(i, value);
        };
        std::optional<IPC::StreamClientConnection::AsyncReplyID> result;
        if (i % 4 < 2)
            result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReply1 { i }, WTF::move(completionHandler), defaultDestinationID());
        else
            result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyNotStreamEncodable { i }, WTF::move(completionHandler), defaultDestinationID());
        EXPECT_TRUE(!!result);
    }
    while (replies.size() < 60u)
        RunLoop::currentSingleton().cycle();
    for (uint64_t i = 100u; i < 160u; ++i) {
        auto reply = replies.find(i);
        ASSERT_NE(reply, replies.end());
        EXPECT_EQ(reply->value, i % 2 ? uint64_t { 0 } : i); // Odd messages are cancelled.
    }
}

// Tests that waiting for any async reply dispatches a reply that has already arrived, without waiting.
TEST_P(StreamMessageTest, WaitForAnyAsyncReplyAndDispatchImmediatelyDispatchesArrivedReply)
{
    auto cleanup = localReferenceBarrier();
    std::optional<uint64_t> reply;
    auto result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder { 5 }, [&](uint64_t value) {
        reply = value;
    }, defaultDestinationID());
    ASSERT_TRUE(!!result);
    EXPECT_TRUE(waitForIncomingMessageCount(m_clientConnection->connectionForTesting(), 1, defaultTimeout));
    EXPECT_FALSE(reply);
    IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately(0_s);
    EXPECT_EQ(IPC::Error::NoError, error);
    EXPECT_EQ(reply.value_or(0), 5u);
}

// Tests that waiting for any async reply, with the default timeout, waits for a reply that arrives during the wait.
TEST_P(StreamMessageTest, WaitForAnyAsyncReplyAndDispatchImmediatelyWaitsForReply)
{
    auto cleanup = localReferenceBarrier();
    // Block the server until the client waits.
    std::atomic<bool> serverIsBlocked = false;
    BinarySemaphore unblockServer;
    serverQueue().dispatch([&] {
        serverIsBlocked = true;
        unblockServer.wait();
    });
    while (!serverIsBlocked)
        RunLoop::currentSingleton().cycle();

    std::optional<uint64_t> reply;
    auto result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder { 5 }, [&](uint64_t value) {
        reply = value;
    }, defaultDestinationID());
    ASSERT_TRUE(!!result);
    Ref unblocker = Thread::create("StreamMessageTest unblocker"_s, [&] {
        sleep(100_ms);
        unblockServer.signal();
    });
    IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately();
    EXPECT_EQ(IPC::Error::NoError, error);
    EXPECT_EQ(reply.value_or(0), 5u);
    unblocker->waitForCompletion();
}

// Tests that waiting for any async reply times out when the reply does not arrive.
TEST_P(StreamMessageTest, WaitForAnyAsyncReplyAndDispatchImmediatelyUnrepliedIsTimeout)
{
    auto cleanup = localReferenceBarrier();
    std::atomic<bool> serverIsBlocked = false;
    BinarySemaphore unblockServer;
    serverQueue().dispatch([&] {
        serverIsBlocked = true;
        unblockServer.wait();
    });
    while (!serverIsBlocked)
        RunLoop::currentSingleton().cycle();

    std::optional<uint64_t> reply;
    auto result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder { 5 }, [&](uint64_t value) {
        reply = value;
    }, defaultDestinationID());
    ASSERT_TRUE(!!result);
    IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately(300_ms);
    EXPECT_EQ(IPC::Error::Timeout, error);
    EXPECT_FALSE(reply);

    unblockServer.signal();
    error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately();
    EXPECT_EQ(IPC::Error::NoError, error);
    EXPECT_EQ(reply.value_or(0), 5u);
}

TEST_P(StreamMessageTest, InvalidatedWaitForAnyAsyncReplyAndDispatchImmediatelyIsInvalidConnection)
{
    auto cleanup = localReferenceBarrier();
    m_clientConnection->invalidate();
    IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately(300_ms);
    EXPECT_EQ(IPC::Error::InvalidConnection, error);
}

// Tests that waiting for any async reply dispatches a cancelled reply.
TEST_P(StreamMessageTest, WaitForAnyAsyncReplyAndDispatchImmediatelyDispatchesCancelledReply)
{
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setAsyncMessageHandler([](IPC::StreamServerConnection&, IPC::Decoder&) {
        return true; // Unhandled message.
    });
    std::optional<uint64_t> reply;
    auto result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder { 5 }, [&](uint64_t value) {
        reply = value;
    }, defaultDestinationID());
    ASSERT_TRUE(!!result);
    IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately();
    EXPECT_EQ(IPC::Error::NoError, error);
    EXPECT_EQ(reply.value_or(1), 0u); // Cancelled.
}

// Tests that waiting for any async reply does not dispatch the replies of messages without ReplyCanDispatchOutOfOrder,
// and that these replies are then dispatched in the order they arrived in.
TEST_P(StreamMessageTest, WaitForAnyAsyncReplyAndDispatchImmediatelySkipsInOrderReplies)
{
    auto cleanup = localReferenceBarrier();
    Vector<uint64_t> replies;
    auto addReply = [&](uint64_t value) {
        replies.append(value);
    };
    EXPECT_TRUE(!!m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReply1 { 1 }, addReply, defaultDestinationID()));
    EXPECT_TRUE(!!m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder { 2 }, addReply, defaultDestinationID()));
    EXPECT_TRUE(!!m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReply1 { 3 }, addReply, defaultDestinationID()));
    Ref connection = m_clientConnection->connectionForTesting();
    EXPECT_TRUE(waitForIncomingMessageCount(connection, 3, defaultTimeout));

    IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately(0_s);
    EXPECT_EQ(IPC::Error::NoError, error);
    EXPECT_EQ(replies, Vector<uint64_t>({ 2 }));

    error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately(0_s);
    EXPECT_EQ(IPC::Error::Timeout, error);
    EXPECT_EQ(replies, Vector<uint64_t>({ 2 }));
    EXPECT_EQ(connection->pendingMessageCountForTesting(), 2u);

    while (replies.size() < 3)
        RunLoop::currentSingleton().cycle();
    EXPECT_EQ(replies, Vector<uint64_t>({ 2, 1, 3 }));
}

// Tests that waiting for any async reply dispatches one reply per call, in the order the replies arrived in, both for
// messages sent through the stream and for messages sent out of stream.
TEST_P(StreamMessageTest, WaitForAnyAsyncReplyAndDispatchImmediatelyDispatchesOneReply)
{
    auto cleanup = localReferenceBarrier();
    Vector<uint64_t> replies;
    auto addReply = [&](uint64_t value) {
        replies.append(value);
    };
    EXPECT_TRUE(!!m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder { 1 }, addReply, defaultDestinationID()));
    EXPECT_TRUE(!!m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyNotStreamEncodableCanDispatchOutOfOrder { 2 }, addReply, defaultDestinationID()));
    EXPECT_TRUE(!!m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReplyCanDispatchOutOfOrder { 3 }, addReply, defaultDestinationID()));
    EXPECT_TRUE(waitForIncomingMessageCount(m_clientConnection->connectionForTesting(), 3, defaultTimeout));

    for (uint64_t count = 1; count <= 3; ++count) {
        IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately(0_s);
        EXPECT_EQ(IPC::Error::NoError, error);
        ASSERT_EQ(replies.size(), count);
        EXPECT_EQ(replies.last(), count);
    }
    IPC::Error error = m_clientConnection->waitForAnyAsyncReplyAndDispatchImmediately(0_s);
    EXPECT_EQ(IPC::Error::Timeout, error);
    EXPECT_EQ(replies.size(), 3u);
}

TEST_P(StreamMessageTest, SendSyncMessage)
{
    const uint32_t messageCount = 2004u;
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setSyncMessageHandler([] (IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        connection.sendSyncReply<MockSyncMessage>(decoder.syncRequestID(), *value);
        return true;
    });
    for (uint32_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->sendSync(MockSyncMessage { i }, defaultDestinationID());
        EXPECT_TRUE(result.succeeded());
        if (result.succeeded()) {
            auto [sameValue] = result.reply();
            EXPECT_EQ(i, sameValue);
        }
    }
    m_clientConnection->invalidate();
}

TEST_P(StreamMessageTest, SendSyncMessageWithReceiverEncodedReplyInStream)
{
    const uint32_t messageCount = 2004u;
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setSyncMessageHandler([](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        auto buffer = connection.beginSyncReplyInStream();
        EXPECT_TRUE(!!buffer);
        if (!buffer)
            return true;
        // A reply that differs from the request cannot be read back from the request's own bytes.
        uint32_t reply = *value + 1;
        size_t padding = distanceToMultipleOf<alignof(uint32_t)>(reinterpret_cast<uintptr_t>(buffer->data()));
        memcpySpan(buffer->subspan(padding), asBytes(singleElementSpan(reply)));
        return true;
    });
    for (uint32_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->sendSync(MockSyncMessage { i }, defaultDestinationID());
        EXPECT_TRUE(result.succeeded());
        if (result.succeeded()) {
            auto [replyValue] = result.reply();
            EXPECT_EQ(i + 1, replyValue);
        }
    }
    m_clientConnection->invalidate();
}

TEST_P(StreamMessageTest, SendSyncMessageWithReceiverEncodedReplyOutOfStream)
{
    const uint32_t messageCount = 2004u;
    auto cleanup = localReferenceBarrier();
    std::atomic<unsigned> buffersAfterAbandonCount { 0 };
    m_mockServerReceiver->setSyncMessageHandler([&](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        EXPECT_TRUE(!!connection.beginSyncReplyInStream());
        connection.abandonSyncReplyInStream();
        if (connection.beginSyncReplyInStream().has_value())
            ++buffersAfterAbandonCount;
        auto encoder = makeUniqueRef<IPC::Encoder>(IPC::MessageName::SyncMessageReply, decoder.syncRequestID().toUInt64());
        uint32_t reply = *value + 1;
        encoder.get() << reply;
        connection.sendSyncReplyOutOfStream(WTF::move(encoder));
        return true;
    });
    for (uint32_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->sendSync(MockSyncMessage { i }, defaultDestinationID());
        EXPECT_TRUE(result.succeeded());
        if (result.succeeded()) {
            auto [replyValue] = result.reply();
            EXPECT_EQ(i + 1, replyValue);
        }
    }
    EXPECT_EQ(buffersAfterAbandonCount.load(), 0u);
    m_clientConnection->invalidate();
}

TEST_P(StreamMessageTest, SendSyncMessageWithReceiverEncodedReplySentAfterDispatch)
{
    const uint32_t messageCount = 2004u;
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setSyncMessageHandler([this](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        EXPECT_TRUE(!!connection.beginSyncReplyInStream());
        connection.abandonSyncReplyInStream();
        uint32_t reply = *value + 1;
        // Runs once no stream message is being processed, so the reply goes straight to the connection.
        serverQueue().dispatch([connection = Ref { connection }, syncRequestID = decoder.syncRequestID(), reply] {
            auto encoder = makeUniqueRef<IPC::Encoder>(IPC::MessageName::SyncMessageReply, syncRequestID.toUInt64());
            encoder.get() << reply;
            connection->sendSyncReplyOutOfStream(WTF::move(encoder));
        });
        return true;
    });
    for (uint32_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->sendSync(MockSyncMessage { i }, defaultDestinationID());
        EXPECT_TRUE(result.succeeded());
        if (result.succeeded()) {
            auto [replyValue] = result.reply();
            EXPECT_EQ(i + 1, replyValue);
        }
    }
    m_clientConnection->invalidate();
}

TEST_P(StreamMessageTest, InvalidMessageReportedAfterDispatch)
{
    auto cleanup = localReferenceBarrier();
    bool firstReportResult = false;
    bool isValidAfterFirstReport = true;
    bool secondReportResult = true;
    m_mockServerReceiver->setAsyncMessageHandler([&](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        // Report once the dispatch has returned, as a handler that waited would.
        serverQueue().dispatch([&, connection = Ref { connection }, name = decoder.messageName()] {
            firstReportResult = connection->didReceiveInvalidMessageAfterDispatch(name);
            isValidAfterFirstReport = connection->connection().isValid();
            secondReportResult = connection->didReceiveInvalidMessageAfterDispatch(name);
        });
        return true;
    });
    m_clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID());
    m_clientConnection->flushSentMessages();

    std::optional invalidMessageName = m_mockServerReceiver->waitForInvalidMessage(defaultTimeout);
    ASSERT_TRUE(invalidMessageName.has_value());
    EXPECT_EQ(*invalidMessageName, MockStreamTestMessage1::name());
    // The function that reported may still be running.
    localReferenceBarrier();
    EXPECT_TRUE(firstReportResult);
    EXPECT_FALSE(isValidAfterFirstReport);
    EXPECT_FALSE(secondReportResult);
}

TEST_P(StreamMessageTest, MessagePendingBehindInvalidMessageReportIsNotDispatched)
{
    auto cleanup = localReferenceBarrier();
    std::atomic<unsigned> handlerCallCount { 0 };
    BinarySemaphore reportFunctionStarted;
    BinarySemaphore secondMessageSent;
    m_mockServerReceiver->setAsyncMessageHandler([&](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        if (handlerCallCount++)
            return true;
        // Runs after this dispatch pass and before the next one, which still lists the connection.
        serverQueue().dispatch([&, connection = Ref { connection }, name = decoder.messageName()] {
            reportFunctionStarted.signal();
            EXPECT_TRUE(secondMessageSent.waitFor(defaultTimeout));
            EXPECT_TRUE(connection->didReceiveInvalidMessageAfterDispatch(name));
        });
        return true;
    });
    EXPECT_EQ(m_clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID()), IPC::Error::NoError);
    ASSERT_TRUE(reportFunctionStarted.waitFor(defaultTimeout));
    EXPECT_EQ(m_clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID()), IPC::Error::NoError);
    secondMessageSent.signal();

    std::optional invalidMessageName = m_mockServerReceiver->waitForInvalidMessage(defaultTimeout);
    ASSERT_TRUE(invalidMessageName.has_value());
    EXPECT_EQ(*invalidMessageName, MockStreamTestMessage1::name());
    // Ends after the pass that ran the report has dispatched the connections it listed.
    localReferenceBarrier();
    EXPECT_EQ(handlerCallCount.load(), 1u);
}

TEST_P(StreamMessageTest, BeginSyncReplyInStreamDuringAsyncMessageReturnsNothing)
{
    auto cleanup = localReferenceBarrier();
    std::atomic<unsigned> asyncHandlerCallCount { 0 };
    std::atomic<bool> asyncHandlerGotBuffer { true };
    m_mockServerReceiver->setAsyncMessageHandler([&](IPC::StreamServerConnection& connection, IPC::Decoder&) {
        ++asyncHandlerCallCount;
        asyncHandlerGotBuffer = connection.beginSyncReplyInStream().has_value();
        return true;
    });
    m_mockServerReceiver->setSyncMessageHandler([](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        connection.sendSyncReply<MockSyncMessage>(decoder.syncRequestID(), *value + 1);
        return true;
    });
    EXPECT_EQ(m_clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID()), IPC::Error::NoError);
    auto result = m_clientConnection->sendSync(MockSyncMessage { 7 }, defaultDestinationID());
    ASSERT_TRUE(result.succeeded());
    auto [replyValue] = result.reply();
    EXPECT_EQ(replyValue, 8u);
    EXPECT_EQ(asyncHandlerCallCount.load(), 1u);
    EXPECT_FALSE(asyncHandlerGotBuffer.load());
    m_clientConnection->invalidate();
}

TEST_P(StreamMessageTest, BeginSyncReplyInStreamAfterDispatchReturnsNothing)
{
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setSyncMessageHandler([](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        connection.sendSyncReply<MockSyncMessage>(decoder.syncRequestID(), *value + 1);
        return true;
    });
    auto result = m_clientConnection->sendSync(MockSyncMessage { 7 }, defaultDestinationID());
    ASSERT_TRUE(result.succeeded());
    auto [replyValue] = result.reply();
    EXPECT_EQ(replyValue, 8u);

    bool gotBuffer = true;
    serverQueue().dispatch([&] {
        assertIsCurrent(serverQueue());
        gotBuffer = m_serverConnection->beginSyncReplyInStream().has_value();
    });
    localReferenceBarrier();
    EXPECT_FALSE(gotBuffer);
    m_clientConnection->invalidate();
}

#if ENABLE(IPC_TESTING_API)
TEST_P(StreamMessageTest, SendSyncMessageArrivingOutOfStreamWithReceiverEncodedReply)
{
    const uint32_t messageCount = 20u;
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setSyncMessageHandler([](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        EXPECT_FALSE(connection.beginSyncReplyInStream().has_value());
        auto encoder = makeUniqueRef<IPC::Encoder>(IPC::MessageName::SyncMessageReply, decoder.syncRequestID().toUInt64());
        uint32_t reply = *value + 1;
        encoder.get() << reply;
        connection.sendSyncReplyOutOfStream(WTF::move(encoder));
        return true;
    });
    for (uint32_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->sendSync(MockSyncMessageNotStreamEncodableBoth { i }, defaultDestinationID());
        EXPECT_TRUE(result.succeeded());
        if (result.succeeded()) {
            auto [replyValue] = result.reply();
            EXPECT_EQ(i + 1, replyValue);
        }
    }
    m_clientConnection->invalidate();
}

TEST_P(StreamMessageTest, InvalidMessageReportAfterDispatchIsIgnoredForTesting)
{
    auto cleanup = localReferenceBarrier();
    bool reportResult = false;
    bool isValidAfterReport = false;
    serverQueue().dispatch([&] {
        assertIsCurrent(serverQueue());
        m_serverConnection->setIgnoreInvalidMessageForTesting();
        reportResult = m_serverConnection->didReceiveInvalidMessageAfterDispatch(MockStreamTestMessage1::name());
        isValidAfterReport = m_serverConnection->connection().isValid();
    });
    localReferenceBarrier();
    EXPECT_TRUE(reportResult);
    EXPECT_TRUE(isValidAfterReport);
    EXPECT_TRUE(m_mockServerReceiver->takeInvalidMessages().isEmpty());

    bool reportResultAfterInvalidation = false;
    serverQueue().dispatch([&] {
        assertIsCurrent(serverQueue());
        m_serverConnection->invalidate();
        reportResultAfterInvalidation = m_serverConnection->didReceiveInvalidMessageAfterDispatch(MockStreamTestMessage1::name());
    });
    localReferenceBarrier();
    EXPECT_TRUE(reportResultAfterInvalidation);
}
#endif

TEST_P(StreamMessageTest, ASendSyncMessageNotStreamEncodableReply)
{
    const uint32_t messageCount = 2004u;
    auto cleanup = localReferenceBarrier();
    m_mockServerReceiver->setSyncMessageHandler([] (IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        connection.sendSyncReply<MockSyncMessageNotStreamEncodableReply>(decoder.syncRequestID(), *value);
        return true;
    });
    for (uint32_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->sendSync(MockSyncMessageNotStreamEncodableReply { i }, defaultDestinationID());
        EXPECT_TRUE(result.succeeded());
        if (result.succeeded()) {
            auto [sameValue] = result.reply();
            EXPECT_EQ(i, sameValue);
        }
    }
    m_clientConnection->invalidate();
}

TEST_P(StreamMessageTest, SendWithAsyncReplyOnDispatcher)
{
    auto cleanup = localReferenceBarrier();
    HashSet<uint64_t> replies;
    {
        AutoWorkQueue awq;

        for (uint64_t i = 100u; i < 160u; ++i) {
            m_clientConnection->sendWithAsyncReplyOnDispatcher(MockStreamTestMessageWithAsyncReply1 { i }, awq.queue(), [&, j = i, queue = awq.queue()] (uint64_t value) {
                assertIsCurrent(queue);
                EXPECT_GE(value, 100u) << j;
                replies.add(value);
            }, defaultDestinationID());
        }
        while (replies.size() < 60u)
            RunLoop::currentSingleton().cycle();
        m_clientConnection->invalidate();

        awq.queue()->beginShutdown();
    }
    for (uint64_t i = 100u; i < 160u; ++i)
        EXPECT_TRUE(replies.contains(i));
}

#if ENABLE(IPC_TESTING_API)
// Tests the case where we send a sync reply cancel message for a decoding failure. This is
// for the purposes of JS IPC Testing API to detect when a sync message was not handled.
TEST_P(StreamMessageTest, SyncMessageDecodeFailureCancelled)
{
    const uint32_t messageCount = 20u;
    auto cleanup = localReferenceBarrier();
    serverQueue().dispatch([&] {
        assertIsCurrent(serverQueue());
        m_serverConnection->setIgnoreInvalidMessageForTesting();
    });
    m_mockServerReceiver->setSyncMessageHandler([] (IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint32_t>();
        ASSERT(value);
        if (*value % 2) {
            connection.sendSyncReply<MockSyncMessageNotStreamEncodableBoth>(decoder.syncRequestID(), *value);
            return true;
        }
        // Cause decode error.
        EXPECT_FALSE(decoder.decode<uint64_t>());
        return false;
    });
    for (uint32_t i = 0u; i < messageCount; ++i) {
        auto result = m_clientConnection->sendSync(MockSyncMessageNotStreamEncodableBoth { i }, defaultDestinationID());
        if  (i % 2) {
            EXPECT_TRUE(result.succeeded());
            if (result.succeeded()) {
                auto [sameValue] = result.reply();
                EXPECT_EQ(i, sameValue);
            }
        } else {
            EXPECT_FALSE(result.succeeded());
            EXPECT_EQ(IPC::Error::SyncMessageCancelled, result.error());
        }
    }
    m_clientConnection->invalidate();
}
#endif

INSTANTIATE_TEST_SUITE_P(StreamConnectionSizedBuffer,
    StreamMessageTest,
    testing::Values(6, 7, 8, 9, 14),
    TestParametersToStringFormatter());


class StreamServerDidReceiveInvalidMessageTest : public ::testing::TestWithParam<std::tuple<InvalidMessageTestType>>, public StreamConnectionTestBase {
public:
    StreamServerDidReceiveInvalidMessageTest()
        : m_mockClientReceiver(MockStreamClientConnectionClient::create())
    {
    }

    unsigned bufferSizeLog2() const
    {
        return 8;
    }

    InvalidMessageTestType testType()
    {
        return std::get<0>(GetParam());
    }

    void SetUp() override
    {
        setupBase();
        auto connectionPair = IPC::StreamClientConnection::create(defaultBufferSizeLog2, defaultTimeout);
        ASSERT(connectionPair.has_value());
        auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
        auto serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { }).releaseNonNull();
        m_clientConnection = WTF::move(clientConnection);
        m_clientConnection->open(m_mockClientReceiver);
        m_mockServerReceiver = MockStreamServerConnectionClient::create();
        if (testType() == InvalidMessageTestType::DecodeError) {
            // Cause a decode error by decoding too much.
            m_mockServerReceiver->setAsyncMessageHandler([] (IPC::StreamServerConnection&, IPC::Decoder& decoder) {
                while (std::optional contents = decoder.decode<uint64_t>()) {
                }
                return true;
            });
            m_mockServerReceiver->setSyncMessageHandler([] (IPC::StreamServerConnection&, IPC::Decoder& decoder) {
                while (std::optional contents = decoder.decode<uint64_t>()) {
                }
                return true;
            });
        } else {
            // Cause a validation error, MESSAGE_CHECK.
            m_mockServerReceiver->setAsyncMessageHandler([] (IPC::StreamServerConnection& connection, IPC::Decoder&) {
                connection.markCurrentlyDispatchedMessageAsInvalid("async stream message check"_s);
                return true;
            });
            m_mockServerReceiver->setSyncMessageHandler([] (IPC::StreamServerConnection& connection, IPC::Decoder&) {
                connection.markCurrentlyDispatchedMessageAsInvalid("sync stream message check"_s);
                return true;
            });
        }
        serverQueue().dispatch([this, serverConnection = WTF::move(serverConnection)] () mutable {
            assertIsCurrent(serverQueue());
            m_serverConnection = WTF::move(serverConnection);
            m_serverConnection->open(*m_mockServerReceiver, serverQueue());
            m_serverConnection->startReceivingMessages(*m_mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
        });
        localReferenceBarrier();
    }

    void TearDown() override
    {
        m_clientConnection->invalidate();
        {
            serverQueue().dispatch([&] {
                assertIsCurrent(serverQueue());
                m_serverConnection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
                m_serverConnection->invalidate();
            });
            localReferenceBarrier();
        }
        EXPECT_TRUE(m_mockClientReceiver->checkMessages());
        EXPECT_TRUE(m_mockServerReceiver->checkMessages());
        teardownBase();
    }

protected:
    static TestObjectIdentifier defaultDestinationID()
    {
        return ObjectIdentifier<TestObjectIdentifierTag>(77);
    }

    Ref<MockStreamClientConnectionClient> m_mockClientReceiver;
    RefPtr<IPC::StreamClientConnection> m_clientConnection;
    RefPtr<IPC::StreamConnectionWorkQueue> m_serverQueue;
    RefPtr<IPC::StreamServerConnection> m_serverConnection WTF_GUARDED_BY_CAPABILITY(serverQueue());
    RefPtr<MockStreamServerConnectionClient> m_mockServerReceiver;
};

TEST_P(StreamServerDidReceiveInvalidMessageTest, Async)
{
    constexpr uint64_t messageCount = 2u;
    // Note: here we do not check for errors, since the receiver might already have closed the connection and as such
    // we would get a InvalidConnection.
    for (uint64_t i = 0u; i < messageCount; ++i)
        m_clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID());
    m_clientConnection->flushSentMessages();

    std::optional invalidMessageName = m_mockServerReceiver->waitForInvalidMessage(defaultTimeout);
    ASSERT_TRUE(invalidMessageName.has_value());
    EXPECT_EQ(*invalidMessageName, MockStreamTestMessage1::name());
}

TEST_P(StreamServerDidReceiveInvalidMessageTest, AsyncNotStreamEncodable)
{
    constexpr uint64_t messageCount = 2u;
    // Note: here we do not check for send errors, since the receiver might already have closed the connection and as such
    // we would get a InvalidConnection.
    for (uint64_t i = 0u; i < messageCount; ++i)
        m_clientConnection->send(MockStreamTestMessageNotStreamEncodable { IPC::Semaphore { } }, defaultDestinationID());
    m_clientConnection->flushSentMessages();

    std::optional invalidMessageName = m_mockServerReceiver->waitForInvalidMessage(defaultTimeout);
    ASSERT_TRUE(invalidMessageName.has_value());
    EXPECT_EQ(*invalidMessageName, MockStreamTestMessageNotStreamEncodable::name());
}

TEST_P(StreamServerDidReceiveInvalidMessageTest, AsyncWithReply)
{
    auto cleanup = localReferenceBarrier();

    HashSet<uint64_t> replies;
    for (uint64_t i = 10u; i < 15u; ++i) {
        auto result = m_clientConnection->sendWithAsyncReply(MockStreamTestMessageWithAsyncReply1 { i }, [&, j = i] (uint64_t value) {
            EXPECT_EQ(value, 0u) << j; // Cancel handler returns 0 for uint64_t.
            replies.add(j);
        }, defaultDestinationID());
        EXPECT_TRUE(!!result);
    }
    m_clientConnection->flushSentMessages();

    std::optional invalidMessageName = m_mockServerReceiver->waitForInvalidMessage(defaultTimeout);
    ASSERT_TRUE(invalidMessageName.has_value());
    EXPECT_EQ(*invalidMessageName, MockStreamTestMessageWithAsyncReply1::name());

    while (replies.size() < 5u)
        RunLoop::currentSingleton().cycle();
    for (uint64_t i = 10u; i < 15u; ++i)
        EXPECT_TRUE(replies.contains(i));
}

INSTANTIATE_TEST_SUITE_P(StreamServerConnectionTests,
    StreamServerDidReceiveInvalidMessageTest,
    testing::Values(InvalidMessageTestType::DecodeError, InvalidMessageTestType::ValidationError),
    TestParametersToStringFormatter());

class StreamServerDidRunOutOfMessagesTest : public ::testing::TestWithParam<std::tuple<unsigned>>, public StreamConnectionTestBase {
public:
    unsigned messageCount() const
    {
        return std::get<0>(GetParam());
    }

    void SetUp() override
    {
        setupBase();
        m_connectionA = openConnection();
        m_connectionB = openConnection();
    }

    void TearDown() override
    {
        closeConnection(m_connectionA);
        closeConnection(m_connectionB);
        teardownBase();
    }

protected:
    struct ConnectionPair {
        RefPtr<IPC::StreamClientConnection> clientConnection;
        RefPtr<MockStreamClientConnectionClient> mockClientReceiver;
        RefPtr<IPC::StreamServerConnection> serverConnection;
        RefPtr<MockStreamServerConnectionClient> mockServerReceiver;
    };

    static constexpr unsigned bufferSizeLog2 = 17;

    static TestObjectIdentifier defaultDestinationID()
    {
        return ObjectIdentifier<TestObjectIdentifierTag>(77);
    }

    ConnectionPair openConnection()
    {
        auto connectionPair = IPC::StreamClientConnection::create(bufferSizeLog2, defaultTimeout);
        ASSERT(!!connectionPair);
        auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
        ConnectionPair connection;
        connection.clientConnection = WTF::move(clientConnection);
        connection.mockClientReceiver = MockStreamClientConnectionClient::create();
        connection.clientConnection->open(*connection.mockClientReceiver);
        connection.serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { });
        connection.mockServerReceiver = MockStreamServerConnectionClient::create();
        serverQueue().dispatch([this, serverConnection = connection.serverConnection, mockServerReceiver = connection.mockServerReceiver] {
            assertIsCurrent(serverQueue());
            serverConnection->open(*mockServerReceiver, serverQueue());
            serverConnection->startReceivingMessages(*mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
        });
        localReferenceBarrier();
        return connection;
    }

    void closeConnection(ConnectionPair& connection)
    {
        connection.clientConnection->invalidate();
        serverQueue().dispatch([&] {
            assertIsCurrent(serverQueue());
            connection.serverConnection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
            connection.serverConnection->invalidate();
        });
        localReferenceBarrier();
        EXPECT_TRUE(connection.mockClientReceiver->checkMessages());
        EXPECT_TRUE(connection.mockServerReceiver->checkMessages());
    }

    void send(ConnectionPair& connection, unsigned count)
    {
        for (unsigned i = 0; i < count; ++i) {
            auto result = connection.clientConnection->send(MockStreamTestMessage1 { }, defaultDestinationID());
            EXPECT_EQ(result, IPC::Error::NoError);
        }
    }

    void sendWhileWorkQueueIsBlocked(ConnectionPair& connection, unsigned count)
    {
        serverQueue().dispatch([this] {
            m_workQueueDidBlock.signal();
            m_unblockWorkQueue.wait();
        });
        m_workQueueDidBlock.wait();
        send(connection, count);
        m_unblockWorkQueue.signal();
    }

    void receive(ConnectionPair& connection, unsigned count)
    {
        for (unsigned i = 0; i < count; ++i) {
            auto message = connection.mockServerReceiver->waitForMessage(defaultTimeout);
            EXPECT_EQ(message.messageName, MockStreamTestMessage1::name());
            EXPECT_EQ(message.destinationID, defaultDestinationID().toUInt64());
        }
    }

    static bool waitForDidRunOutOfMessages(ConnectionPair& connection, unsigned count)
    {
        return Util::waitFor([&] {
            return connection.mockServerReceiver->didRunOutOfMessagesCount() >= count;
        });
    }

    ConnectionPair m_connectionA;
    ConnectionPair m_connectionB;
    BinarySemaphore m_workQueueDidBlock;
    BinarySemaphore m_unblockWorkQueue;
};

TEST_P(StreamServerDidRunOutOfMessagesTest, NotSentWithoutMessages)
{
    localReferenceBarrier();
    EXPECT_EQ(m_connectionA.mockServerReceiver->didRunOutOfMessagesCount(), 0u);
    EXPECT_EQ(m_connectionB.mockServerReceiver->didRunOutOfMessagesCount(), 0u);
}

TEST_P(StreamServerDidRunOutOfMessagesTest, SentOnceAfterBurst)
{
    sendWhileWorkQueueIsBlocked(m_connectionA, messageCount());
    receive(m_connectionA, messageCount());
    EXPECT_TRUE(waitForDidRunOutOfMessages(m_connectionA, 1));
    localReferenceBarrier();
    EXPECT_EQ(m_connectionA.mockServerReceiver->didRunOutOfMessagesCount(), 1u);

    sendWhileWorkQueueIsBlocked(m_connectionA, messageCount());
    receive(m_connectionA, messageCount());
    EXPECT_TRUE(waitForDidRunOutOfMessages(m_connectionA, 2));
    localReferenceBarrier();
    EXPECT_EQ(m_connectionA.mockServerReceiver->didRunOutOfMessagesCount(), 2u);
}

TEST_P(StreamServerDidRunOutOfMessagesTest, SentAfterEveryUnpacedSend)
{
    for (unsigned expected = 1; expected <= 3; ++expected) {
        auto before = m_connectionA.mockServerReceiver->didRunOutOfMessagesCount();
        send(m_connectionA, messageCount());
        receive(m_connectionA, messageCount());
        EXPECT_TRUE(waitForDidRunOutOfMessages(m_connectionA, before + 1));
        localReferenceBarrier();
        auto after = m_connectionA.mockServerReceiver->didRunOutOfMessagesCount();
        EXPECT_GE(after, before + 1);
        EXPECT_LE(after, before + messageCount());
    }
}

TEST_P(StreamServerDidRunOutOfMessagesTest, OnlySentToConnectionThatReceivedMessages)
{
    sendWhileWorkQueueIsBlocked(m_connectionA, messageCount());
    receive(m_connectionA, messageCount());
    EXPECT_TRUE(waitForDidRunOutOfMessages(m_connectionA, 1));
    localReferenceBarrier();
    EXPECT_EQ(m_connectionA.mockServerReceiver->didRunOutOfMessagesCount(), 1u);
    EXPECT_EQ(m_connectionB.mockServerReceiver->didRunOutOfMessagesCount(), 0u);

    sendWhileWorkQueueIsBlocked(m_connectionB, messageCount());
    receive(m_connectionB, messageCount());
    EXPECT_TRUE(waitForDidRunOutOfMessages(m_connectionB, 1));
    localReferenceBarrier();
    EXPECT_EQ(m_connectionA.mockServerReceiver->didRunOutOfMessagesCount(), 1u);
    EXPECT_EQ(m_connectionB.mockServerReceiver->didRunOutOfMessagesCount(), 1u);
}

INSTANTIATE_TEST_SUITE_P(StreamServerConnectionTests,
    StreamServerDidRunOutOfMessagesTest,
    testing::Values(1, 10, 999, 1000, 1001, 2000),
    TestParametersToStringFormatter());

struct MockStreamTestMessageWithValue {
    using Arguments = std::tuple<uint64_t>;
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = true;
    static constexpr bool isStreamBatched = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    template<typename Encoder> void encode(Encoder& encoder) { encoder << value; }
    uint64_t value;
};

// Sent out of stream.
struct MockStreamTestMessageWithValueNotStreamEncodable {
    using Arguments = std::tuple<uint64_t>;
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    template<typename Encoder> void encode(Encoder& encoder) { encoder << value; }
    uint64_t value;
};

// Sent out of stream, with an attachment after the value.
struct MockStreamTestMessageWithValueAndAttachment {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << value;
        encoder << WTF::move(semaphore);
    }
    uint64_t value;
    IPC::Semaphore semaphore;
};

#if PLATFORM(COCOA)
// Sent out of stream, since it has attachments.
struct MockStreamTestMessageWithValueAndSendRights {
    static constexpr bool isSync = false;
    static constexpr bool isStreamEncodable = false;
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCStreamTester_EmptyMessage; }
    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << value;
        encoder << WTF::move(sendRights);
    }
    uint64_t value;
    Vector<MachSendRight> sendRights;
};

// A message with attachments is sent out of stream. Past 127 attachments, they do not fit in one Mach message, and are
// sent in pending attachments messages followed by the message with the rest of them. The attachments arrive in the order
// they were encoded, and the message is dispatched in order with the stream messages around it.
TEST_P(StreamMessageTest, SendWithManyAttachments)
{
    auto cleanup = localReferenceBarrier();
    Vector<size_t> attachmentCounts { 0, 1, 126, 127, 128, 254, 255, 300, 1000 };

    // A send right to a port of its own for each attachment index, so that the received attachments can be checked to
    // be the ones sent, in the order they were encoded.
    Vector<MachSendRight> sendRights(std::ranges::max(attachmentCounts), [](size_t) {
        mach_port_t port = MACH_PORT_NULL;
        EXPECT_EQ(mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port), KERN_SUCCESS);
        return MachSendRight::createFromReceiveRight(port);
    });

    // Message 2 * i is a stream message, and message 2 * i + 1 the one with attachmentCounts[i] attachments.
    uint64_t nextValue = 0;
    m_mockServerReceiver->setAsyncMessageHandler([&](IPC::StreamServerConnection&, IPC::Decoder& decoder) {
        auto value = decoder.decode<uint64_t>();
        EXPECT_TRUE(value);
        if (!value)
            return false;
        EXPECT_EQ(*value, nextValue);
        nextValue = *value + 1;
        if (!(*value % 2))
            return false; // Record the message.
        size_t attachmentCount = attachmentCounts[*value / 2];
        SCOPED_TRACE(attachmentCount);
        auto receivedSendRights = decoder.decode<Vector<MachSendRight>>();
        EXPECT_TRUE(receivedSendRights);
        if (!receivedSendRights)
            return false;
        EXPECT_EQ(receivedSendRights->size(), attachmentCount);
        for (size_t i = 0; i < std::min(receivedSendRights->size(), attachmentCount); ++i) {
            if ((*receivedSendRights)[i].sendRight() != sendRights[i].sendRight()) {
                ADD_FAILURE() << "attachment " << i << " is not the one sent";
                break;
            }
        }
        return false; // Record the message.
    });

    for (size_t i = 0; i < attachmentCounts.size(); ++i) {
        EXPECT_EQ(m_clientConnection->send(MockStreamTestMessageWithValue { 2 * i }, defaultDestinationID()), IPC::Error::NoError);
        Vector<MachSendRight> messageSendRights(attachmentCounts[i], [&](size_t j) {
            return MachSendRight { sendRights[j] };
        });
        EXPECT_EQ(m_clientConnection->send(MockStreamTestMessageWithValueAndSendRights { 2 * i + 1, WTF::move(messageSendRights) }, defaultDestinationID()), IPC::Error::NoError);
    }
    for (size_t i = 0; i < 2 * attachmentCounts.size(); ++i) {
        auto message = m_mockServerReceiver->waitForMessage(defaultTimeout);
        EXPECT_EQ(message.messageName, MockStreamTestMessageWithValueAndSendRights::name());
        EXPECT_EQ(message.destinationID, defaultDestinationID().toUInt64());
    }
    m_mockServerReceiver->setAsyncMessageHandler({ });

    for (auto& sendRight : sendRights) {
        auto port = sendRight.sendRight();
        sendRight = { };
        mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_RECEIVE, -1);
    }
}
#endif // PLATFORM(COCOA)

enum class WaitedObjectIdentifierType { };
using WaitedObjectIdentifier = AtomicObjectIdentifier<WaitedObjectIdentifierType>;
class WaitedObject : public ThreadSafeRefCounted<WaitedObject> {
public:
    static Ref<WaitedObject> create(uint64_t value) { return adoptRef(*new WaitedObject(value)); }
    uint64_t value() const { return m_value; }

private:
    explicit WaitedObject(uint64_t value)
        : m_value(value)
    {
    }
    const uint64_t m_value;
};

using WaitedObjectHeap = IPC::ThreadSafeObjectHeap<WaitedObjectIdentifier, RefPtr<WaitedObject>>;

// Stream connections whose message handlers wait for each other without blocking their work queue. The
// handled messages of all connections are recorded in one log, in the order they are handled.
class StreamWaitingMessageTest : public ::testing::Test, public StreamConnectionTestBase {
public:
    void SetUp() override
    {
        setupBase();
        m_otherServerQueue = IPC::StreamConnectionWorkQueue::create("StreamWaitingMessageTest other work queue"_s);
    }

    void TearDown() override
    {
        for (auto& connection : m_connections)
            closeConnection(*connection);
        m_otherServerQueue->stopAndWaitForCompletion();
        teardownBase();
    }

protected:
    // Returns false if the message is deferred.
    using MessageHandler = Function<bool(IPC::StreamServerConnection&, uint64_t value)>;

    struct TestConnection {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(TestConnection);
        uint64_t tag { 0 };
        RefPtr<IPC::StreamConnectionWorkQueue> queue;
        RefPtr<IPC::StreamClientConnection> clientConnection;
        RefPtr<MockStreamClientConnectionClient> mockClientReceiver;
        RefPtr<IPC::StreamServerConnection> serverConnection;
        RefPtr<MockStreamServerConnectionClient> mockServerReceiver;
    };

    static TestObjectIdentifier defaultDestinationID()
    {
        return ObjectIdentifier<TestObjectIdentifierTag>(77);
    }

    static uint64_t entry(uint64_t tag, uint64_t index)
    {
        return (tag << 32) | index;
    }

    IPC::StreamConnectionWorkQueue& otherServerQueue()
    {
        return *m_otherServerQueue;
    }

    // The connections are run in the order they are opened.
    TestConnection& openConnection(uint64_t tag, IPC::StreamConnectionWorkQueue& queue, MessageHandler&& handler = nullptr)
    {
        auto connectionPair = IPC::StreamClientConnection::create(17, defaultTimeout);
        RELEASE_ASSERT(!!connectionPair);
        auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
        auto connection = makeUnique<TestConnection>();
        connection->tag = tag;
        connection->queue = &queue;
        connection->clientConnection = WTF::move(clientConnection);
        connection->mockClientReceiver = MockStreamClientConnectionClient::create();
        connection->clientConnection->open(*connection->mockClientReceiver);
        connection->serverConnection = IPC::StreamServerConnection::tryCreate(WTF::move(serverConnectionHandle), { });
        RELEASE_ASSERT(connection->serverConnection);
        connection->mockServerReceiver = MockStreamServerConnectionClient::create();
        connection->mockServerReceiver->setAsyncMessageHandler([this, handler = WTF::move(handler)](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
            auto value = decoder.decode<uint64_t>().value_or(0);
            if (handler && !handler(connection, value)) {
                connection.markCurrentlyDispatchedMessageAsDeferred();
                return true;
            }
            Locker locker { m_logLock };
            m_log.append(value);
            return true;
        });
        queue.dispatch([serverConnection = connection->serverConnection, mockServerReceiver = connection->mockServerReceiver, protectedQueue = Ref { queue }] {
            serverConnection->open(*mockServerReceiver, protectedQueue);
            serverConnection->startReceivingMessages(*mockServerReceiver, IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
        });
        barrier(queue);
        m_connections.append(WTF::move(connection));
        return *m_connections.last();
    }

    void closeConnection(TestConnection& connection)
    {
        connection.clientConnection->invalidate();
        connection.queue->dispatch([&] {
            connection.serverConnection->stopReceivingMessages(IPC::receiverName(MockStreamTestMessage1::name()), defaultDestinationID().toUInt64());
            connection.serverConnection->invalidate();
        });
        barrier(*connection.queue);
        EXPECT_TRUE(connection.mockClientReceiver->checkMessages());
        EXPECT_TRUE(connection.mockServerReceiver->checkMessages());
    }

    static void barrier(IPC::StreamConnectionWorkQueue& queue)
    {
        BinarySemaphore semaphore;
        queue.dispatch([&] {
            semaphore.signal();
        });
        semaphore.wait();
    }

    void block(IPC::StreamConnectionWorkQueue& queue)
    {
        BinarySemaphore didBlock;
        queue.dispatch([&] {
            didBlock.signal();
            m_unblock.wait();
        });
        didBlock.wait();
    }

    void unblock()
    {
        m_unblock.signal();
    }

    static void send(TestConnection& connection, uint64_t index)
    {
        EXPECT_EQ(connection.clientConnection->send(MockStreamTestMessageWithValue { entry(connection.tag, index) }, defaultDestinationID()), IPC::Error::NoError);
    }

    static void sendOutOfStream(TestConnection& connection, uint64_t index)
    {
        EXPECT_EQ(connection.clientConnection->send(MockStreamTestMessageWithValueNotStreamEncodable { entry(connection.tag, index) }, defaultDestinationID()), IPC::Error::NoError);
    }

    Vector<uint64_t> log()
    {
        Locker locker { m_logLock };
        return m_log;
    }

    bool waitForLogSize(size_t size)
    {
        return Util::waitFor([&] {
            Locker locker { m_logLock };
            return m_log.size() >= size;
        });
    }

    // A handler that reads the object of `readReference` from `m_heap` for the message `index`, and records what it read.
    MessageHandler readObjectHandler(uint64_t tag, uint64_t index, IPC::ObjectIdentifierReadReference<WaitedObjectIdentifier> readReference)
    {
        return [this, readMessage = entry(tag, index), readReference](IPC::StreamServerConnection& connection, uint64_t value) {
            if (value != readMessage)
                return true;
            auto read = readReference;
            auto object = m_heap.read(connection, WTF::move(read));
            if (!object)
                return false;
            m_readObject = *object ? (*object)->value() : 0;
            return true;
        };
    }

    // A handler that adds `object` to `m_heap` for the message `index`.
    MessageHandler addObjectHandler(uint64_t tag, uint64_t index, IPC::ObjectIdentifierReference<WaitedObjectIdentifier> reference, uint64_t object)
    {
        return [this, addMessage = entry(tag, index), reference, object](IPC::StreamServerConnection&, uint64_t value) {
            if (value == addMessage)
                EXPECT_TRUE(m_heap.add(reference, WaitedObject::create(object)));
            return true;
        };
    }

    WaitedObjectHeap m_heap;
    IPC::ObjectIdentifierReferenceTracker<WaitedObjectIdentifier> m_referenceTracker { WaitedObjectIdentifier::generate() };
    std::atomic<uint64_t> m_readObject { 0 };
    RefPtr<IPC::StreamConnectionWorkQueue> m_otherServerQueue;
    Vector<std::unique_ptr<TestConnection>> m_connections;
    BinarySemaphore m_unblock;
    Lock m_logLock;
    Vector<uint64_t> m_log WTF_GUARDED_BY_LOCK(m_logLock);
};

TEST_F(StreamWaitingMessageTest, DeferredMessageIsDispatchedAgainWhenWokenUp)
{
    std::atomic<bool> canHandle { false };
    std::atomic<unsigned> dispatchCount { 0 };
    auto& waiting = openConnection(1, serverQueue(), [&](IPC::StreamServerConnection& connection, uint64_t value) {
        if (value != entry(1, 0))
            return true;
        ++dispatchCount;
        EXPECT_TRUE(connection.canCurrentlyDispatchedMessageWait());
        return canHandle.load();
    });
    auto& other = openConnection(2, serverQueue());
    send(waiting, 0);
    send(waiting, 1);
    send(other, 0);
    EXPECT_TRUE(waitForLogSize(1));
    barrier(serverQueue());
    barrier(serverQueue());
    // The deferred message holds back the messages after it, but not the other connection.
    EXPECT_EQ(log(), Vector<uint64_t>({ entry(2, 0) }));
    EXPECT_GE(dispatchCount.load(), 1u);
    canHandle = true;
    serverQueue().wakeUp();
    EXPECT_TRUE(waitForLogSize(3));
    EXPECT_EQ(log(), Vector<uint64_t>({ entry(2, 0), entry(1, 0), entry(1, 1) }));
}

TEST_F(StreamWaitingMessageTest, DeferredOutOfStreamMessageIsDecodedAgainWhenWokenUp)
{
    std::atomic<bool> canHandle { false };
    std::atomic<unsigned> dispatchCount { 0 };
    auto& waiting = openConnection(1, serverQueue(), [&](IPC::StreamServerConnection& connection, uint64_t value) {
        if (value != entry(1, 1))
            return true;
        ++dispatchCount;
        EXPECT_TRUE(connection.canCurrentlyDispatchedMessageWait());
        return canHandle.load();
    });
    auto& other = openConnection(2, serverQueue());
    send(waiting, 0);
    sendOutOfStream(waiting, 1);
    send(waiting, 2);
    sendOutOfStream(waiting, 3);
    send(other, 0);
    EXPECT_TRUE(waitForLogSize(2));
    barrier(serverQueue());
    barrier(serverQueue());
    // The deferred message holds back the messages after it, also the other out-of-stream messages.
    EXPECT_EQ(log(), Vector<uint64_t>({ entry(1, 0), entry(2, 0) }));
    EXPECT_GE(dispatchCount.load(), 1u);
    unsigned dispatchCountBeforeWakeUp = dispatchCount;
    canHandle = true;
    serverQueue().wakeUp();
    EXPECT_TRUE(waitForLogSize(5));
    // The message is decoded again from the start of its arguments.
    EXPECT_EQ(log(), Vector<uint64_t>({ entry(1, 0), entry(2, 0), entry(1, 1), entry(1, 2), entry(1, 3) }));
    EXPECT_GT(dispatchCount.load(), dispatchCountBeforeWakeUp);
}

TEST_F(StreamWaitingMessageTest, OutOfStreamMessageWithAttachmentsCannotWait)
{
    std::atomic<bool> didDispatch { false };
    std::atomic<bool> canWait { true };
    auto& connection = openConnection(1, serverQueue(), [&](IPC::StreamServerConnection& connection, uint64_t value) {
        if (value == entry(1, 0)) {
            canWait = connection.canCurrentlyDispatchedMessageWait();
            didDispatch = true;
        }
        return true;
    });
    EXPECT_EQ(connection.clientConnection->send(MockStreamTestMessageWithValueAndAttachment { entry(1, 0), IPC::Semaphore { } }, defaultDestinationID()), IPC::Error::NoError);
    EXPECT_TRUE(waitForLogSize(1));
    EXPECT_TRUE(didDispatch.load());
    // Decoding the message again would need the attachments that the arguments took.
    EXPECT_FALSE(canWait.load());
}

TEST_F(StreamWaitingMessageTest, HeapReadWaitsForObjectAddedOnSameWorkQueue)
{
    auto readReference = m_referenceTracker.read();
    auto& consumer = openConnection(1, serverQueue(), readObjectHandler(1, 0, readReference));
    auto& producer = openConnection(2, serverQueue(), addObjectHandler(2, 0, m_referenceTracker.add(), 42));
    block(serverQueue());
    send(consumer, 0);
    send(consumer, 1);
    send(producer, 0);
    unblock();
    EXPECT_TRUE(waitForLogSize(3));
    // The consumer runs first, so it reads before the producer adds the object.
    EXPECT_EQ(log(), Vector<uint64_t>({ entry(2, 0), entry(1, 0), entry(1, 1) }));
    EXPECT_EQ(m_readObject.load(), 42u);
}

TEST_F(StreamWaitingMessageTest, HeapReadWaitsForObjectAddedOnOtherWorkQueue)
{
    auto readReference = m_referenceTracker.read();
    auto& consumer = openConnection(1, serverQueue(), readObjectHandler(1, 0, readReference));
    auto& producer = openConnection(2, otherServerQueue(), addObjectHandler(2, 0, m_referenceTracker.add(), 42));
    block(otherServerQueue());
    send(consumer, 0);
    send(consumer, 1);
    send(producer, 0);
    barrier(serverQueue());
    barrier(serverQueue());
    EXPECT_TRUE(log().isEmpty());
    unblock();
    EXPECT_TRUE(waitForLogSize(3));
    EXPECT_EQ(log(), Vector<uint64_t>({ entry(2, 0), entry(1, 0), entry(1, 1) }));
    EXPECT_EQ(m_readObject.load(), 42u);
}

TEST_F(StreamWaitingMessageTest, HeapReadOfObjectThatIsNeverAddedKeepsWaiting)
{
    auto readReference = m_referenceTracker.read();
    auto& consumer = openConnection(1, serverQueue(), readObjectHandler(1, 0, readReference));
    auto& other = openConnection(2, serverQueue());
    send(consumer, 0);
    send(consumer, 1);
    // The other connection keeps running while the consumer waits.
    send(other, 0);
    EXPECT_TRUE(waitForLogSize(1));
    // Clearing the heap wakes up the work queue, but the object is still not added.
    m_heap.clear();
    send(other, 1);
    EXPECT_TRUE(waitForLogSize(2));
    barrier(serverQueue());
    barrier(serverQueue());
    EXPECT_EQ(log(), Vector<uint64_t>({ entry(2, 0), entry(2, 1) }));
}

TEST_F(StreamWaitingMessageTest, HeapDoesNotKeepWorkQueueOfTornDownConnectionAlive)
{
    RefPtr queue = IPC::StreamConnectionWorkQueue::create("StreamWaitingMessageTest torn down work queue"_s);
    ThreadSafeWeakPtr<IPC::StreamConnectionWorkQueue> weakQueue { *queue };
    auto reference = m_referenceTracker.add();
    auto readReference = m_referenceTracker.read();
    std::atomic<unsigned> dispatchCount { 0 };
    auto& consumer = openConnection(1, *queue, [&](IPC::StreamServerConnection& connection, uint64_t) {
        ++dispatchCount;
        auto read = readReference;
        return !!m_heap.read(connection, WTF::move(read));
    });
    send(consumer, 0);
    EXPECT_TRUE(Util::waitFor([&] {
        return dispatchCount.load() >= 1;
    }));
    closeConnection(consumer);
    m_connections.removeFirstMatching([&](auto& connection) {
        return connection.get() == &consumer;
    });
    queue->stopAndWaitForCompletion();
    queue = nullptr;
    // The message is still deferred, waiting for the object.
    EXPECT_TRUE(log().isEmpty());
    EXPECT_FALSE(weakQueue.get());
    // Adding the object does not wake up the destroyed work queue.
    EXPECT_TRUE(m_heap.add(reference, WaitedObject::create(42)));
}

TEST_F(StreamWaitingMessageTest, HeapReadInSyncMessageDoesNotWait)
{
    auto& consumer = openConnection(1, serverQueue());
    auto readReference = m_referenceTracker.read();
    consumer.mockServerReceiver->setSyncMessageHandler([&](IPC::StreamServerConnection& connection, IPC::Decoder& decoder) {
        EXPECT_TRUE(!!decoder.decode<uint32_t>());
        EXPECT_FALSE(connection.canCurrentlyDispatchedMessageWait());
        auto read = readReference;
        auto object = m_heap.read(connection, WTF::move(read));
        // The handler of a sync message cannot defer it, so the read does not wait.
        EXPECT_TRUE(!!object);
        connection.sendSyncReply<MockSyncMessage>(decoder.syncRequestID(), object && *object ? static_cast<uint32_t>((*object)->value()) : 0u);
        return true;
    });
    auto result = consumer.clientConnection->sendSync(MockSyncMessage { 7 }, defaultDestinationID());
    ASSERT_TRUE(result.succeeded());
    auto [reply] = result.reply();
    EXPECT_EQ(reply, 0u);
}

}

}
