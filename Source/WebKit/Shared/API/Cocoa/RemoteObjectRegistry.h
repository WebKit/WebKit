/*
 * Copyright (C) 2013-2019 Apple Inc. All rights reserved.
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

#include "MessageReceiver.h"
#include "WebKitSharedExportMacros.h"
#include "WebPageProxyIdentifier.h"
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakObjCPtr.h>
#include <wtf/WeakPtr.h>

OBJC_CLASS _WKRemoteObjectRegistry;

namespace Messages::RemoteObjectRegistry {
class CallReplyBlock;
class InvokeMethod;
class ReleaseUnusedReplyBlock;
}

namespace WebKit {

class RemoteObjectInvocation;
class UserData;

class RemoteObjectRegistry : public IPC::MessageReceiver {
    WTF_MAKE_TZONE_ALLOCATED(RemoteObjectRegistry);
public:
    WEBKIT_SHARED_EXPORT virtual ~RemoteObjectRegistry();

    WEBKIT_SHARED_EXPORT virtual void sendInvocation(const RemoteObjectInvocation&);
    void sendReplyBlock(uint64_t replyID, const UserData& blockInvocation);
    void sendUnusedReply(uint64_t replyID);

    // IPC::MessageReceiver
    WEBKIT_SHARED_EXPORT void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

protected:
    WEBKIT_SHARED_EXPORT explicit RemoteObjectRegistry(_WKRemoteObjectRegistry *);
private:
    virtual void send(Messages::RemoteObjectRegistry::InvokeMethod&&) = 0;
    virtual void send(Messages::RemoteObjectRegistry::CallReplyBlock&&) = 0;
    virtual void send(Messages::RemoteObjectRegistry::ReleaseUnusedReplyBlock&&) = 0;
    virtual void addPendingReply(uint64_t) { }
    virtual void removePendingReply(uint64_t) { }

    // Message handlers
    void invokeMethod(const RemoteObjectInvocation&);
    void callReplyBlock(IPC::Connection& connection, uint64_t replyID, const UserData& blockInvocation);
    void releaseUnusedReplyBlock(uint64_t replyID);

    WeakObjCPtr<_WKRemoteObjectRegistry> m_remoteObjectRegistry;
};

} // namespace WebKit
