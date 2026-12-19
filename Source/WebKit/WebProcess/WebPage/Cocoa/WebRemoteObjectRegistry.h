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

#include "RemoteObjectRegistry.h"
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebKit {

class WebPage;

class WebRemoteObjectRegistry final : public RemoteObjectRegistry, public RefCounted<WebRemoteObjectRegistry> {
    WTF_MAKE_TZONE_ALLOCATED(WebRemoteObjectRegistry);
public:
    static Ref<WebRemoteObjectRegistry> create(_WKRemoteObjectRegistry *remoteObjectRegistry, WebPage& page)
    {
        return adoptRef(*new WebRemoteObjectRegistry(remoteObjectRegistry, page));
    }

    ~WebRemoteObjectRegistry();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }
    
    void close();
    
private:
    WebRemoteObjectRegistry(_WKRemoteObjectRegistry *, WebPage&);

    void send(Messages::RemoteObjectRegistry::InvokeMethod&&) final;
    void send(Messages::RemoteObjectRegistry::CallReplyBlock&&) final;
    void send(Messages::RemoteObjectRegistry::ReleaseUnusedReplyBlock&&) final;
    template<typename M> void sendMessage(M&&);

    WeakPtr<WebPage> m_page;
};

} // namespace WebKit
