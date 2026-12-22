/*
 * Copyright (C) 2021-2026 Apple Inc. All rights reserved.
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

#include "DaemonConnection.h"

#if PLATFORM(COCOA)
#include "Logging.h"
#include <wtf/RunLoop.h>
#include <wtf/darwin/DispatchExtras.h>
#include <wtf/darwin/XPCExtras.h>
#include <wtf/text/UTF8CStringView.h>
#endif

// Include only where ConnectionToMachService is explicitly instantiated; on Cocoa that needs Objective-C++.

namespace WebKit {

namespace Daemon {

#if PLATFORM(COCOA)

// Work around a clang static analyzer bug where [[clang::suppress]] doesn't work in some template functions.
inline void logMachServiceInterrupted(const UTF8CString& machServiceName)
{
    RELEASE_LOG(IPC, "Connection to mach service %s is interrupted", machServiceName);
}

template<typename Traits>
void ConnectionToMachService<Traits>::initializeConnectionIfNeeded() const
{
    if (m_connection)
        return;
    m_connection = adoptOSObject(xpcConnectionCreateMachService(m_machServiceName, mainDispatchQueueSingleton(), 0));
    xpc_connection_set_event_handler(m_connection.get(), [weakThis = WeakPtr { *this }](xpc_object_t event) {
        // Promote `weakThis` to a stack-local strong reference before doing anything else.
        // Clearing m_connection below may release the last strong reference to the
        // xpc_connection (and thus to this very event-handler block), which would free
        // the captured `weakThis` while we are still executing inside the block.
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        if (event == XPC_ERROR_CONNECTION_INVALID) {
#if HAVE(XPC_CONNECTION_COPY_INVALIDATION_REASON)
            auto reason = std::unique_ptr<char[]>(xpc_connection_copy_invalidation_reason(protectedThis->m_connection.get()));
            SAFE_WTFLOGALWAYS("Failed to connect to mach service %s, reason: %s", protectedThis->m_machServiceName, UTF8CStringView::unsafeFromUTF8(reason.get()));
#else
            SAFE_WTFLOGALWAYS("Failed to connect to mach service %s, likely because it is not registered with launchd", protectedThis->m_machServiceName);
#endif
        }
        if (event == XPC_ERROR_CONNECTION_INTERRUPTED) {
            logMachServiceInterrupted(protectedThis->m_machServiceName);
            // Daemon crashed, we will need to make a new connection to a new instance of the daemon.
            protectedThis->m_connection = nullptr;
        }
        protectedThis->connectionReceivedEvent(event);
    });
    xpc_connection_activate(m_connection.get());

    newConnectionWasInitialized();
}

template<typename Traits>
void ConnectionToMachService<Traits>::send(typename Traits::MessageType messageType, EncodedMessage&& message) const
{
    initializeConnectionIfNeeded();
    OSObjectPtr dictionary = dictionaryFromMessage(messageType, WTF::move(message));
    Connection::send(dictionary.get());
}

template<typename Traits>
void ConnectionToMachService<Traits>::sendWithReply(typename Traits::MessageType messageType, EncodedMessage&& message, CompletionHandler<void(EncodedMessage&&)>&& completionHandler) const
{
    ASSERT(RunLoop::isMain());
    initializeConnectionIfNeeded();

    OSObjectPtr dictionary = dictionaryFromMessage(messageType, WTF::move(message));
    Connection::sendWithReply(dictionary.get(), [completionHandler = WTF::move(completionHandler)](xpc_object_t reply) mutable {
        if (xpc_get_type(reply) != XPC_TYPE_DICTIONARY) {
            if (reply == XPC_ERROR_CONNECTION_INTERRUPTED)
                LOG_ERROR("ConnectionToMachService::sendWithReply: connection is interrupted");
            else
                ASSERT_NOT_REACHED();
            return completionHandler({ });
        }
        if (xpc_dictionary_get_uint64(reply, Traits::protocolVersionKey) != Traits::protocolVersionValue) {
            ASSERT_NOT_REACHED();
            return completionHandler({ });
        }
        completionHandler(xpcDictionaryGetData(reply, Traits::protocolEncodedMessageKey));
    });
}

#else

template<typename Traits>
void ConnectionToMachService<Traits>::initializeConnectionIfNeeded() const
{
}

template<typename Traits>
void ConnectionToMachService<Traits>::send(typename Traits::MessageType, EncodedMessage&&) const
{
}

template<typename Traits>
void ConnectionToMachService<Traits>::sendWithReply(typename Traits::MessageType, EncodedMessage&&, CompletionHandler<void(EncodedMessage&&)>&& completionHandler) const
{
    completionHandler({ });
}

#endif // PLATFORM(COCOA)

} // namespace Daemon

} // namespace WebKit
