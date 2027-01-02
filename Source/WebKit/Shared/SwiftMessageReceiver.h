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

#if ENABLE(SWIFT_IPC)

#include "MessageReceiver.h"
#include "WorkQueueMessageReceiver.h"
#include <memory>
#include <wtf/Ref.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>

namespace WebKit {
// A Swift class, declared here because a header cannot include WebKit-Swift.h.
class IPCDispatchTarget;
}

namespace IPC {

class SwiftMessageReceiver final : public MessageReceiver, public ThreadSafeRefCounted<SwiftMessageReceiver, WTF::DestructionThread::MainRunLoop> {
    WTF_MAKE_TZONE_ALLOCATED(SwiftMessageReceiver);
public:
    static Ref<SwiftMessageReceiver> create(WebKit::IPCDispatchTarget&&);
    ~SwiftMessageReceiver();

    // The connection takes references on its receive thread, and a removal on any thread can drop the last.
    void ref() const final { ThreadSafeRefCounted::ref(); }
    void deref() const final { ThreadSafeRefCounted::deref(); }

private:
    explicit SwiftMessageReceiver(WebKit::IPCDispatchTarget&&);

    void didReceiveMessage(Connection&, Decoder&) final;
    void didReceiveSyncMessage(Connection&, Decoder&, UniqueRef<Encoder>&) final;

    // Destroyed with the adapter, on the main run loop, which is what releases a main-thread Swift receiver there.
    const std::unique_ptr<WebKit::IPCDispatchTarget> m_target;
};

class SwiftWorkQueueMessageReceiver final : public WorkQueueMessageReceiver<WTF::DestructionThread::Any> {
    WTF_MAKE_TZONE_ALLOCATED(SwiftWorkQueueMessageReceiver);
public:
    static Ref<SwiftWorkQueueMessageReceiver> create(WebKit::IPCDispatchTarget&&);
    ~SwiftWorkQueueMessageReceiver();

private:
    explicit SwiftWorkQueueMessageReceiver(WebKit::IPCDispatchTarget&&);

    void didReceiveMessage(Connection&, Decoder&) final;
    void didReceiveSyncMessage(Connection&, Decoder&, UniqueRef<Encoder>&) final;

    const std::unique_ptr<WebKit::IPCDispatchTarget> m_target;
};

} // namespace IPC

#endif // ENABLE(SWIFT_IPC)
