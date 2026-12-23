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
#include "RemoteVideoToolboxPluginDecoderProxy.h"

#if ENABLE(GPU_PROCESS) && PLATFORM(MAC)

#include "Connection.h"
#include "Logging.h"
#include "RemoteVideoToolboxPluginDecoderProxyMessages.h"
#include <WebCore/MediaSamplesDecoder.h>
#include <WebCore/TrackInfo.h>

namespace WebKit {
using namespace WebCore;

RemoteVideoToolboxPluginDecoderProxy::RemoteVideoToolboxPluginDecoderProxy(IPC::Connection& connection)
    : m_connection { connection }
    , m_queue { WorkQueue::create("RemoteVideoToolboxPluginDecoderProxy"_s, WorkQueue::QOS::UserInteractive) }
{
    connection.addWorkQueueMessageReceiver(Messages::RemoteVideoToolboxPluginDecoderProxy::messageReceiverName(), m_queue, *this);
}

RemoteVideoToolboxPluginDecoderProxy::~RemoteVideoToolboxPluginDecoderProxy()
{
    ASSERT(!m_connection.get());
}

void RemoteVideoToolboxPluginDecoderProxy::stopListeningForIPC()
{
    if (RefPtr connection = std::exchange(m_connection, nullptr))
        connection->removeWorkQueueMessageReceiver(Messages::RemoteVideoToolboxPluginDecoderProxy::messageReceiverName());
}

void RemoteVideoToolboxPluginDecoderProxy::createDecoder(RemoteVideoToolboxPluginDecoderIdentifier identifier, Ref<const TrackInfo>&& info, CompletionHandler<void(bool)>&& completionHandler)
{
    assertIsCurrent(m_queue.get());

    if (!info->isVideo()) {
        RELEASE_LOG_ERROR(Media, "RemoteVideoToolboxPluginDecoderProxy::createDecoder refused decoder %" PRIu64, identifier.toUInt64());
        completionHandler(false);
        return;
    }

    MediaSamplesDecoder::create(info, { MediaSamplesDecoder::Filter::InProcess, MediaSamplesDecoder::Filter::SoftwareAllowed, MediaSamplesDecoder::Filter::ForceSoftware, MediaSamplesDecoder::Filter::UseSharedMemory })->whenSettled(m_queue, [protectedThis = Ref { *this }, identifier, completionHandler = WTF::move(completionHandler)](auto&& result) mutable {
        assertIsCurrent(protectedThis->m_queue.get());
        if (!result) {
            RELEASE_LOG_ERROR(Media, "RemoteVideoToolboxPluginDecoderProxy::createDecoder failed to create decoder %" PRIu64, identifier.toUInt64());
            completionHandler(false);
            return;
        }
        protectedThis->m_decoders.set(identifier, WTF::move(*result));
        RELEASE_LOG(Media, "RemoteVideoToolboxPluginDecoderProxy::createDecoder created decoder %" PRIu64, identifier.toUInt64());
        completionHandler(true);
    });
}

void RemoteVideoToolboxPluginDecoderProxy::decode(RemoteVideoToolboxPluginDecoderIdentifier identifier, MediaSamplesBlock&& block, CompletionHandler<void(std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&&)>&& completionHandler)
{
    assertIsCurrent(m_queue.get());

    RefPtr decoder = m_decoders.get(identifier);
    if (!decoder) {
        completionHandler(makeUnexpected(PlatformMediaError::DecoderCreationError));
        return;
    }

    decoder->decode(WTF::move(block))->whenSettled(m_queue, [completionHandler = WTF::move(completionHandler)](auto&& result) mutable {
        completionHandler(WTF::move(result));
    });
}

void RemoteVideoToolboxPluginDecoderProxy::drain(RemoteVideoToolboxPluginDecoderIdentifier identifier, CompletionHandler<void(std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&&)>&& completionHandler)
{
    assertIsCurrent(m_queue.get());

    RefPtr decoder = m_decoders.get(identifier);
    if (!decoder) {
        completionHandler(makeUnexpected(PlatformMediaError::DecoderCreationError));
        return;
    }

    decoder->drain()->whenSettled(m_queue, [completionHandler = WTF::move(completionHandler)](auto&& result) mutable {
        completionHandler(WTF::move(result));
    });
}

void RemoteVideoToolboxPluginDecoderProxy::releaseDecoder(RemoteVideoToolboxPluginDecoderIdentifier identifier)
{
    assertIsCurrent(m_queue.get());
    RELEASE_LOG(Media, "RemoteVideoToolboxPluginDecoderProxy::releaseDecoder releasing decoder %" PRIu64, identifier.toUInt64());
    m_decoders.remove(identifier);
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && PLATFORM(MAC)
