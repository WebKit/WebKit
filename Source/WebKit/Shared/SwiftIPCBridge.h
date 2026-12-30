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

#pragma once

#include <wtf/Platform.h>

#if ENABLE(SWIFT_IPC)

// Swift holds a WTF::WorkQueue, which is a shared reference in Swift only through its base class's annotation.
#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
#error "ENABLE(SWIFT_IPC) needs ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)"
#endif

#include <atomic>
#include <optional>
#include <span>
#include <wtf/Compiler.h>
#include <wtf/Forward.h>
#include <wtf/Function.h>
#include <wtf/Noncopyable.h>
#include <wtf/Ref.h>
#include <wtf/SwiftBridging.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/Variant.h>
#include <wtf/WorkQueue.h>
#include <wtf/text/WTFString.h>

namespace WebKit {
struct SharedPreferencesForWebProcess;
}

namespace IPC {

class Connection;
class SwiftMessageReceiver;
class SwiftWorkQueueMessageReceiver;
enum class ReceiverName : uint8_t;

// What reply the sender of a message waits for.
enum class SwiftIPCExpectedReply : uint8_t {
    None,
    Synchronous,
    Asynchronous,
};

struct SwiftIPCMessageHeader {
    uint16_t name;
    SwiftIPCExpectedReply expectedReply;
    uint64_t replyID;
};

// Swift can spell this type only through an alias.
using SwiftIPCMessageBody = std::span<const uint8_t>;

// What Swift holds for a registered receiver, until it removes it.
class SwiftIPCReceiverRegistration final : public ThreadSafeRefCounted<SwiftIPCReceiverRegistration> {
    WTF_MAKE_TZONE_ALLOCATED(SwiftIPCReceiverRegistration);
    WTF_MAKE_NONCOPYABLE(SwiftIPCReceiverRegistration);
public:
    using Receiver = Variant<Ref<SwiftMessageReceiver>, Ref<SwiftWorkQueueMessageReceiver>>;

    static Ref<SwiftIPCReceiverRegistration> create(Ref<Connection>&&, ReceiverName, uint64_t destinationID, Receiver&&);
    ~SwiftIPCReceiverRegistration();

    // Any thread, also from a dispatch to the receiver. Only the first call removes; the destructor removes if nothing has.
    void remove();

private:
    SwiftIPCReceiverRegistration(Ref<Connection>&&, ReceiverName, uint64_t destinationID, Receiver&&);

    const Ref<Connection> m_connection;
    const ReceiverName m_receiverName;
    const uint64_t m_destinationID;
    // Keeps the adapter alive while the connection may still post to it, which FunctionDispatcherQueue's WeakRef needs.
    const Receiver m_receiver;
    std::atomic<bool> m_isRemoved { false };
} SWIFT_UNCHECKED_SENDABLE;

// What the Swift adapter in SwiftIPCTransport.swift holds a connection as.
class SwiftIPCConnectionHandle final : public ThreadSafeRefCounted<SwiftIPCConnectionHandle> {
    WTF_MAKE_TZONE_ALLOCATED(SwiftIPCConnectionHandle);
public:
    // Called for EnabledBy checks on the thread of whichever receiver is dispatching, so on several threads, possibly at once.
    using SharedPreferencesFunction = Function<std::optional<WebKit::SharedPreferencesForWebProcess>()>;

    static Ref<SwiftIPCConnectionHandle> create(Ref<Connection>&&, SharedPreferencesFunction&& = nullptr);
    ~SwiftIPCConnectionHandle();

    // Names are raw integers here, as Swift has them.

    bool isFeatureEnabled(uint16_t feature) const;

    // Only during the dispatch of the message from this connection, on its thread.
    void markDispatchedMessageInvalid(uint16_t messageName, const String& reason) const;

    // Any thread.
    void reportInvalidMessage(uint16_t messageName, const String& reason) const;
    void sendAsyncReply(uint16_t replyName, uint64_t replyID, NOESCAPE_FOR_SWIFT std::span<const uint8_t> body) const;
    void sendAsyncReplyCancel(uint64_t replyID) const;
    void sendSyncReply(uint64_t syncRequestID, NOESCAPE_FOR_SWIFT std::span<const uint8_t> body) const;
    void sendSyncReplyCancel(uint64_t syncRequestID) const;

    // Main thread, the connection's dispatcher. Each takes its dispatch target from Swift, as C++ cannot receive it as an argument.
    Ref<SwiftIPCReceiverRegistration> addMainThreadReceiver(uint8_t receiverName, uint64_t destinationID);
    Ref<SwiftIPCReceiverRegistration> addWorkQueueReceiver(WorkQueue&, uint8_t receiverName, uint64_t destinationID);

private:
    SwiftIPCConnectionHandle(Ref<Connection>&&, SharedPreferencesFunction&&);

    // No preferences enable no feature.
    std::optional<WebKit::SharedPreferencesForWebProcess> sharedPreferences() const;

    const Ref<Connection> m_connection;
    // Destroyed on whichever thread drops the last reference, as is the handle.
    const SharedPreferencesFunction m_sharedPreferences;
} SWIFT_UNCHECKED_SENDABLE;

} // namespace IPC

#endif // ENABLE(SWIFT_IPC)
