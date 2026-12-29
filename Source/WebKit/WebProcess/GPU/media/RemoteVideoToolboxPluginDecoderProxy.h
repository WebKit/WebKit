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

#if ENABLE(GPU_PROCESS) && PLATFORM(MAC)

#include "RemoteVideoToolboxPluginDecoderIdentifier.h"
#include "WorkQueueMessageReceiver.h"
#include <WebCore/MediaSamplesBlock.h>
#include <WebCore/PlatformMediaError.h>
#include <wtf/CompletionHandler.h>
#include <wtf/HashMap.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/WorkQueue.h>

namespace IPC {
class Connection;
class Decoder;
}

namespace WebCore {
class MediaSamplesDecoder;
class TrackInfo;
}

namespace WebKit {

class RemoteVideoToolboxPluginDecoderProxy final : public IPC::WorkQueueMessageReceiver<WTF::DestructionThread::Any> {
public:
    static Ref<RemoteVideoToolboxPluginDecoderProxy> create(IPC::Connection& connection) { return adoptRef(*new RemoteVideoToolboxPluginDecoderProxy(connection)); }
    ~RemoteVideoToolboxPluginDecoderProxy();

    void stopListeningForIPC();

    void didReceiveMessage(IPC::Connection&, IPC::Decoder&);

private:
    explicit RemoteVideoToolboxPluginDecoderProxy(IPC::Connection&);

    // Messages
    void createDecoder(RemoteVideoToolboxPluginDecoderIdentifier, Ref<const WebCore::TrackInfo>&&, CompletionHandler<void(bool)>&&);
    void decode(RemoteVideoToolboxPluginDecoderIdentifier, WebCore::MediaSamplesBlock&&, CompletionHandler<void(std::expected<Vector<WebCore::MediaSamplesBlock>, WebCore::PlatformMediaError>&&)>&&);
    void drain(RemoteVideoToolboxPluginDecoderIdentifier, CompletionHandler<void(std::expected<Vector<WebCore::MediaSamplesBlock>, WebCore::PlatformMediaError>&&)>&&);
    void releaseDecoder(RemoteVideoToolboxPluginDecoderIdentifier);

    ThreadSafeWeakPtr<IPC::Connection> m_connection;
    const Ref<WorkQueue> m_queue;
    HashMap<RemoteVideoToolboxPluginDecoderIdentifier, Ref<WebCore::MediaSamplesDecoder>> m_decoders WTF_GUARDED_BY_CAPABILITY(m_queue.get());
};

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && PLATFORM(MAC)
