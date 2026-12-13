/*
 * Copyright (C) 2018-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "LibWebRTCRtpReceiverBackend.h"

#if ENABLE(WEB_RTC) && USE(LIBWEBRTC)

#include "Document.h"
#include "DocumentPage.h"
#include "LibWebRTCAudioModule.h"
#include "LibWebRTCDtlsTransportBackend.h"
#include "LibWebRTCProvider.h"
#include "LibWebRTCRtpReceiverTransformBackend.h"
#include "LibWebRTCUtils.h"
#include "Page.h"
#include "RTCRtpTransformBackend.h"
#include "RealtimeIncomingAudioSource.h"
#include "RealtimeIncomingVideoSource.h"
#include "Settings.h"
#include <webrtc/rtc_base/time_utils.h>
#include <wtf/MonotonicTime.h>
#include <wtf/ReducedResolutionSeconds.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/WallTime.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(LibWebRTCRtpReceiverBackend);

LibWebRTCRtpReceiverBackendAndSource LibWebRTCRtpReceiverBackend::create(Document& document, Ref<webrtc::RtpReceiverInterface>&& rtcReceiverMoveIn)
{
    Ref rtcReceiver = WTF::move(rtcReceiverMoveIn);
    RefPtr source = [&] -> RefPtr<RealtimeMediaSource> {
        auto rtcTrack = rtcReceiver->track();
        switch (rtcReceiver->media_type()) {
        case webrtc::MediaType::ANY:
        case webrtc::MediaType::DATA:
        case webrtc::MediaType::UNSUPPORTED:
            break;
        case webrtc::MediaType::AUDIO: {
            // This is a cast from a webrtc type, not much we can do to make it safe.
            SUPPRESS_MEMORY_UNSAFE_CAST webrtc::scoped_refptr<webrtc::AudioTrackInterface> audioTrack { static_cast<webrtc::AudioTrackInterface*>(rtcTrack.get()) };
            Ref source = RealtimeIncomingAudioSource::create(toRef(WTF::move(audioTrack)), fromStdString(rtcTrack->id()));
            if (document.page()) {
                auto& webRTCProvider = downcast<LibWebRTCProvider>(document.page()->webRTCProvider());
                source->setAudioModule(webRTCProvider.audioModule());
            }
            return source;
        }
        case webrtc::MediaType::VIDEO: {
            // This is a cast from a webrtc type, not much we can do to make it safe.
            SUPPRESS_MEMORY_UNSAFE_CAST webrtc::scoped_refptr<webrtc::VideoTrackInterface> videoTrack { static_cast<webrtc::VideoTrackInterface*>(rtcTrack.get()) };
            Ref source = RealtimeIncomingVideoSource::create(toRef(WTF::move(videoTrack)), fromStdString(rtcTrack->id()));
            if (document.settings().webRTCMediaPipelineAdditionalLoggingEnabled())
                source->enableFrameRatedMonitoring();
            return source;
        }
        }
        return nullptr;
    }();
    RELEASE_ASSERT(source);

    // Remote source is initially muted and will be unmuted when receiving the first packet.
    source->setMuted(true);

    auto backend = makeUniqueRef<LibWebRTCRtpReceiverBackend>(WTF::move(rtcReceiver), *source);
    return { WTF::move(backend), source.releaseNonNull() };
}

LibWebRTCRtpReceiverBackend::LibWebRTCRtpReceiverBackend(Ref<webrtc::RtpReceiverInterface>&& rtcReceiver, RealtimeMediaSource& source)
    : m_rtcReceiver(WTF::move(rtcReceiver))
    , m_source(source)
{
    m_rtcReceiver->SetObserver(this);
}

LibWebRTCRtpReceiverBackend::~LibWebRTCRtpReceiverBackend()
{
    if (RefPtr transformBackend = m_transformBackend)
        transformBackend->detachFromOwningBackend();
    m_rtcReceiver->SetObserver(nullptr);
}

RTCRtpParameters LibWebRTCRtpReceiverBackend::getParameters()
{
    return toRTCRtpParameters(m_rtcReceiver->GetParameters());
}

double LibWebRTCRtpReceiverBackend::webrtcToWallTimeOffset() const
{
    if (!m_webrtcToWallTimeOffset) {
        auto currentWebRTCTime = webrtc::TimeMillis();
        auto currentWallTime = WallTime::now();
        m_webrtcToWallTimeOffset = currentWallTime.secondsSinceEpoch().milliseconds() - currentWebRTCTime;
    }
    return *m_webrtcToWallTimeOffset;
}

static inline void fillRTCRtpContributingSource(RTCRtpContributingSource& source, const webrtc::RtpSource& rtcSource, double webrtcToWallTimeOffset, Seconds timeResolution)
{
    source.timestamp = ReducedResolutionSeconds::reduce(Seconds::fromMilliseconds(rtcSource.timestamp().ms() + webrtcToWallTimeOffset), timeResolution).milliseconds();
    source.rtpTimestamp = rtcSource.rtp_timestamp();
    source.source = rtcSource.source_id();
    if (rtcSource.audio_level())
        source.audioLevel = (*rtcSource.audio_level() == 127) ? 0 : pow(10, -*rtcSource.audio_level() / 20);
}

static inline RTCRtpContributingSource toRTCRtpContributingSource(const webrtc::RtpSource& rtcSource, double webrtcToWallTimeOffset, Seconds timeResolution)
{
    RTCRtpContributingSource source;
    fillRTCRtpContributingSource(source, rtcSource, webrtcToWallTimeOffset, timeResolution);
    return source;
}

static inline RTCRtpSynchronizationSource toRTCRtpSynchronizationSource(const webrtc::RtpSource& rtcSource, double webrtcToWallTimeOffset, Seconds timeResolution)
{
    RTCRtpSynchronizationSource source;
    fillRTCRtpContributingSource(source, rtcSource, webrtcToWallTimeOffset, timeResolution);
    return source;
}

Vector<RTCRtpContributingSource> LibWebRTCRtpReceiverBackend::getContributingSources(Seconds timeResolution) const
{
    Vector<RTCRtpContributingSource> sources;
    auto offset = webrtcToWallTimeOffset();
    for (auto& rtcSource : m_rtcReceiver->GetSources()) {
        if (rtcSource.source_type() == webrtc::RtpSourceType::CSRC)
            sources.append(toRTCRtpContributingSource(rtcSource, offset, timeResolution));
    }
    return sources;
}

Vector<RTCRtpSynchronizationSource> LibWebRTCRtpReceiverBackend::getSynchronizationSources(Seconds timeResolution) const
{
    Vector<RTCRtpSynchronizationSource> sources;
    auto offset = webrtcToWallTimeOffset();
    for (auto& rtcSource : m_rtcReceiver->GetSources()) {
        if (rtcSource.source_type() == webrtc::RtpSourceType::SSRC)
            sources.append(toRTCRtpSynchronizationSource(rtcSource, offset, timeResolution));
    }
    return sources;
}

Ref<RTCRtpTransformBackend> LibWebRTCRtpReceiverBackend::rtcRtpTransformBackend()
{
    if (!m_transformBackend)
        lazyInitialize(m_transformBackend, LibWebRTCRtpReceiverTransformBackend::create(m_rtcReceiver.get()));
    return *m_transformBackend;
}

std::unique_ptr<RTCDtlsTransportBackend> LibWebRTCRtpReceiverBackend::dtlsTransportBackend()
{
    RefPtr backend = toRefPtr(m_rtcReceiver->dtls_transport());
    return backend ? makeUnique<LibWebRTCDtlsTransportBackend>(backend.releaseNonNull()) : nullptr;
}

void LibWebRTCRtpReceiverBackend::setJitterBufferTarget(std::optional<double> valueInMillisecond)
{
    m_rtcReceiver->SetJitterBufferMinimumDelay(valueInMillisecond ? std::make_optional(*valueInMillisecond / 1000.0) : std::nullopt);
}

void LibWebRTCRtpReceiverBackend::OnFirstPacketReceivedAfterReceptiveChange(webrtc::MediaType)
{
    callOnMainThread([source = m_source] {
        if (RefPtr protectedSource = source.get())
            protectedSource->setMuted(false);
    });
}

} // namespace WebCore

#endif // ENABLE(WEB_RTC) && USE(LIBWEBRTC)
