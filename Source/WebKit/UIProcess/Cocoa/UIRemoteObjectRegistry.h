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

#include "ProcessThrottler.h"
#include "RemoteObjectRegistry.h"
#include <wtf/HashMap.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebKit {

class WebPageProxy;

class UIRemoteObjectRegistry final : public RemoteObjectRegistry, public RefCounted<UIRemoteObjectRegistry> {
    WTF_MAKE_TZONE_ALLOCATED(UIRemoteObjectRegistry);
public:
    static Ref<UIRemoteObjectRegistry> create(_WKRemoteObjectRegistry *remoteObjectRegistry, WebPageProxy& page)
    {
        return adoptRef(*new UIRemoteObjectRegistry(remoteObjectRegistry, page));
    }

    ~UIRemoteObjectRegistry();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    void sendInvocation(const RemoteObjectInvocation&) final;

private:
    UIRemoteObjectRegistry(_WKRemoteObjectRegistry *, WebPageProxy&);

    void send(Messages::RemoteObjectRegistry::InvokeMethod&&) final;
    void send(Messages::RemoteObjectRegistry::CallReplyBlock&&) final;
    void send(Messages::RemoteObjectRegistry::ReleaseUnusedReplyBlock&&) final;
    template<typename M> void sendMessage(M&&);

    void addPendingReply(uint64_t replyID) final;
    void removePendingReply(uint64_t replyID) final;
    RefPtr<ProcessThrottler::BackgroundActivity> backgroundActivity(ASCIILiteral);

    WeakPtr<WebPageProxy> m_page;
    HashMap<uint64_t, RefPtr<ProcessThrottler::BackgroundActivity>> m_pendingReplies;
};

} // namespace WebKit
