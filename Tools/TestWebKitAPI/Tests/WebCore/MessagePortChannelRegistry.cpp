/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <WebCore/MessagePortChannel.h>
#include <WebCore/MessagePortChannelRegistry.h>
#include <WebCore/MessageWithMessagePorts.h>
#include <WebCore/ProcessIdentifier.h>
#include <wtf/MainThread.h>

namespace TestWebKitAPI {

using namespace WebCore;

static MessagePortIdentifier makePort(ProcessIdentifier process)
{
    return { process, PortIdentifier::generate() };
}

static MessageWithMessagePorts messageCarrying(const MessagePortIdentifier& port, const MessagePortIdentifier& remote)
{
    return { nullptr, { { port, remote } } };
}

static void expectTransferredPortClosed(MessagePortChannelRegistry& registry, const MessagePortIdentifier& transferredPort, const MessagePortIdentifier& remainingPort)
{
    RefPtr channel = registry.existingChannelContainingPort(remainingPort);
    ASSERT_TRUE(channel);

    EXPECT_FALSE(registry.didPostMessageToRemote({ nullptr, { } }, transferredPort));
    EXPECT_FALSE(channel->hasAnyMessagesPendingOrInFlight());

    registry.didCloseMessagePort(remainingPort, MessagePortStatus::Closed);
    channel = nullptr;
    EXPECT_FALSE(registry.existingChannelContainingPort(remainingPort));

    registry.didCloseMessagePort(transferredPort, MessagePortStatus::Closed);
}

TEST(MessagePortChannelRegistry, MessageToClosedPortClosesTransferredPorts)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();

    auto a1 = makePort(process);
    auto a2 = makePort(process);
    auto b1 = makePort(process);
    auto b2 = makePort(process);
    registry.didCreateMessagePortChannel(a1, a2);
    registry.didCreateMessagePortChannel(b1, b2);

    registry.didCloseMessagePort(a2, MessagePortStatus::Closed);
    registry.didDisentangleMessagePort(b2);
    EXPECT_FALSE(registry.didPostMessageToRemote(messageCarrying(b2, b1), a2));

    expectTransferredPortClosed(registry, b2, b1);
    registry.didCloseMessagePort(a1, MessagePortStatus::Closed);
}

TEST(MessagePortChannelRegistry, MessageToDestroyedChannelClosesTransferredPorts)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();

    auto a1 = makePort(process);
    auto a2 = makePort(process);
    auto b1 = makePort(process);
    auto b2 = makePort(process);
    registry.didCreateMessagePortChannel(a1, a2);
    registry.didCreateMessagePortChannel(b1, b2);

    registry.didCloseMessagePort(a1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(a2, MessagePortStatus::Closed);
    ASSERT_FALSE(registry.existingChannelContainingPort(a2));

    registry.didDisentangleMessagePort(b2);
    EXPECT_FALSE(registry.didPostMessageToRemote(messageCarrying(b2, b1), a2));

    expectTransferredPortClosed(registry, b2, b1);
}

TEST(MessagePortChannelRegistry, ClosingPortWithPendingMessagesClosesTransferredPorts)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();

    auto a1 = makePort(process);
    auto a2 = makePort(process);
    auto b1 = makePort(process);
    auto b2 = makePort(process);
    registry.didCreateMessagePortChannel(a1, a2);
    registry.didCreateMessagePortChannel(b1, b2);

    registry.didDisentangleMessagePort(b2);
    EXPECT_TRUE(registry.didPostMessageToRemote(messageCarrying(b2, b1), a2));
    registry.didCloseMessagePort(a2, MessagePortStatus::Closed);

    expectTransferredPortClosed(registry, b2, b1);
    registry.didCloseMessagePort(a1, MessagePortStatus::Closed);
}

TEST(MessagePortChannelRegistry, DeliveredMessageKeepsTransferredPortsOpen)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();

    auto a1 = makePort(process);
    auto a2 = makePort(process);
    auto b1 = makePort(process);
    auto b2 = makePort(process);
    registry.didCreateMessagePortChannel(a1, a2);
    registry.didCreateMessagePortChannel(b1, b2);

    registry.didDisentangleMessagePort(b2);
    EXPECT_TRUE(registry.didPostMessageToRemote(messageCarrying(b2, b1), a2));

    Vector<MessageWithMessagePorts> received;
    registry.takeAllMessagesForPort(a2, [&](Vector<MessageWithMessagePorts>&& messages, CompletionHandler<void()>&& completionHandler) {
        received = WTF::move(messages);
        completionHandler();
    });
    ASSERT_EQ(received.size(), 1u);
    ASSERT_EQ(received[0].transferredPorts.size(), 1u);
    EXPECT_EQ(received[0].transferredPorts[0].first, b2);

    registry.didEntangleLocalToRemote(b2, b1, process);
    EXPECT_TRUE(registry.didPostMessageToRemote({ nullptr, { } }, b2));

    registry.didCloseMessagePort(a1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(a2, MessagePortStatus::Closed);
    registry.didCloseMessagePort(b1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(b2, MessagePortStatus::Closed);
    EXPECT_FALSE(registry.existingChannelContainingPort(b1));
}

static void transferPortToProcess(MessagePortChannelRegistry& registry, const MessagePortIdentifier& port, const MessagePortIdentifier& remote, ProcessIdentifier origin, ProcessIdentifier destination)
{
    registry.didDisentangleMessagePort(port);
    registry.recordPendingTransferOrigin(port, origin);
    registry.recordPendingTransferDestination(port, destination);
    EXPECT_TRUE(registry.claimPendingTransferDestination(port, destination));
    registry.didEntangleLocalToRemote(port, remote, destination);
}

static void expectPortOpenInProcess(MessagePortChannelRegistry& registry, const MessagePortIdentifier& port, ProcessIdentifier process)
{
    RefPtr channel = registry.existingChannelContainingPort(port);
    EXPECT_TRUE(channel);
    if (!channel)
        return;
    EXPECT_EQ(channel->processForPort(port), std::optional { process });
    EXPECT_TRUE(registry.didPostMessageToRemote({ nullptr, { } }, port));
}

TEST(MessagePortChannelRegistry, MessageToClosedPortKeepsEntangledCarriedPortsOpen)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();
    auto otherProcess = ProcessIdentifier::generate();

    auto a1 = makePort(process);
    auto a2 = makePort(process);
    auto b1 = makePort(process);
    auto b2 = makePort(process);
    registry.didCreateMessagePortChannel(a1, a2);
    registry.didCreateMessagePortChannel(b1, b2);

    transferPortToProcess(registry, b2, b1, process, otherProcess);

    registry.didCloseMessagePort(a2, MessagePortStatus::Closed);
    EXPECT_FALSE(registry.didPostMessageToRemote(messageCarrying(b2, b1), a2));

    expectPortOpenInProcess(registry, b2, otherProcess);

    registry.didCloseMessagePort(a1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(b1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(b2, MessagePortStatus::Closed);
    EXPECT_FALSE(registry.existingChannelContainingPort(b1));
}

TEST(MessagePortChannelRegistry, MessageToDestroyedChannelKeepsEntangledCarriedPortsOpen)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();
    auto otherProcess = ProcessIdentifier::generate();

    auto a1 = makePort(process);
    auto a2 = makePort(process);
    auto b1 = makePort(process);
    auto b2 = makePort(process);
    registry.didCreateMessagePortChannel(a1, a2);
    registry.didCreateMessagePortChannel(b1, b2);

    transferPortToProcess(registry, b2, b1, process, otherProcess);

    registry.didCloseMessagePort(a1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(a2, MessagePortStatus::Closed);
    EXPECT_FALSE(registry.existingChannelContainingPort(a2));
    EXPECT_FALSE(registry.didPostMessageToRemote(messageCarrying(b2, b1), a2));

    expectPortOpenInProcess(registry, b2, otherProcess);

    registry.didCloseMessagePort(b1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(b2, MessagePortStatus::Closed);
    EXPECT_FALSE(registry.existingChannelContainingPort(b1));
}

TEST(MessagePortChannelRegistry, EntanglingTransferredPortConsumesPendingTransferOrigin)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();
    auto otherProcess = ProcessIdentifier::generate();

    auto b1 = makePort(process);
    auto b2 = makePort(process);
    registry.didCreateMessagePortChannel(b1, b2);

    transferPortToProcess(registry, b2, b1, process, otherProcess);

    EXPECT_FALSE(registry.claimPendingTransferOrigin(b2, process));

    registry.didCloseMessagePort(b1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(b2, MessagePortStatus::Closed);
    EXPECT_FALSE(registry.existingChannelContainingPort(b1));
}

TEST(MessagePortChannelRegistry, DroppedMessageClosesOnlyPortsTheSenderTransferred)
{
    WTF::initializeMainThread();
    auto registryOwner = makeUnique<MessagePortChannelRegistry>();
    auto& registry = *registryOwner;
    auto process = ProcessIdentifier::generate();
    auto otherProcess = ProcessIdentifier::generate();

    auto b1 = makePort(process);
    auto b2 = makePort(process);
    auto c1 = makePort(otherProcess);
    auto c2 = makePort(otherProcess);
    auto d1 = makePort(otherProcess);
    auto d2 = makePort(otherProcess);
    registry.didCreateMessagePortChannel(b1, b2);
    registry.didCreateMessagePortChannel(c1, c2);
    registry.didCreateMessagePortChannel(d1, d2);

    registry.didDisentangleMessagePort(b2);
    registry.recordPendingTransferOrigin(b2, process);
    registry.didDisentangleMessagePort(c2);
    registry.recordPendingTransferOrigin(c2, otherProcess);

    registry.didDropMessageFromProcess({ { b2, b1 }, { c2, c1 }, { d2, d1 } }, process);

    expectTransferredPortClosed(registry, b2, b1);

    RefPtr channel = registry.existingChannelContainingPort(c2);
    EXPECT_TRUE(channel);
    EXPECT_TRUE(registry.didPostMessageToRemote({ nullptr, { } }, c2));
    EXPECT_TRUE(registry.claimPendingTransferOrigin(c2, otherProcess));
    channel = nullptr;

    expectPortOpenInProcess(registry, d2, otherProcess);

    registry.didCloseMessagePort(c1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(c2, MessagePortStatus::Closed);
    registry.didCloseMessagePort(d1, MessagePortStatus::Closed);
    registry.didCloseMessagePort(d2, MessagePortStatus::Closed);
    EXPECT_FALSE(registry.existingChannelContainingPort(c1));
    EXPECT_FALSE(registry.existingChannelContainingPort(d1));
}

} // namespace TestWebKitAPI
