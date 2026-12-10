/*
 * Copyright (C) 2015 Ericsson AB. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer
 *    in the documentation and/or other materials provided with the
 *    distribution.
 * 3. Neither the name of Ericsson nor the names of its contributors
 *    may be used to endorse or promote products derived from this
 *    software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "RTCRtpSender.h"

#if ENABLE(WEB_RTC)

#include "ContextDestructionObserverInlines.h"
#include "JSDOMPromiseDeferred.h"
#include "Logging.h"
#include "RTCDTMFSender.h"
#include "RTCDTMFSenderBackend.h"
#include "RTCEncodedStreamProducer.h"
#include "RTCPeerConnection.h"
#include "RTCRtpCapabilities.h"
#include "RTCRtpTransceiver.h"
#include "ScriptWrappableInlines.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

#if !RELEASE_LOG_DISABLED
#define LOGIDENTIFIER_SENDER Logger::LogSiteIdentifier(logClassName(), __func__, protect(m_connection)->logIdentifier())
#else
#define LOGIDENTIFIER_SENDER
#endif

WTF_MAKE_TZONE_ALLOCATED_IMPL(RTCRtpSender);

Ref<RTCRtpSender> RTCRtpSender::create(RTCPeerConnection& connection, Ref<MediaStreamTrack>&& trackMoveIn, Ref<RTCRtpSenderBackend>&& backend)
{
    Ref track = WTF::move(trackMoveIn);
    auto sender = adoptRef(*new RTCRtpSender(connection, String(track->kind()), WTF::move(backend)));
    sender->setTrack(WTF::move(track));
    return sender;
}

Ref<RTCRtpSender> RTCRtpSender::create(RTCPeerConnection& connection, String&& trackKind, Ref<RTCRtpSenderBackend>&& backend)
{
    return adoptRef(*new RTCRtpSender(connection, WTF::move(trackKind), WTF::move(backend)));
}

RTCRtpSender::RTCRtpSender(RTCPeerConnection& connection, String&& trackKind, Ref<RTCRtpSenderBackend>&& backend)
    : m_trackKind(WTF::move(trackKind))
    , m_backend(WTF::move(backend))
    , m_connection(connection)
#if !RELEASE_LOG_DISABLED
    , m_logger(connection.logger())
    , m_logIdentifier(connection.logIdentifier())
#endif
{
}

RTCRtpSender::~RTCRtpSender()
{
    if (m_transform)
        m_transform->detachFromSender(*this);
}

void RTCRtpSender::setTrackToNull()
{
    ASSERT(m_track);
    m_trackId = { };
    m_track = nullptr;
}

void RTCRtpSender::stop()
{
    if (m_transform)
        m_transform->detachFromSender(*this);

    m_trackId = { };
    m_isStopped = true;
}

void RTCRtpSender::setTrack(Ref<MediaStreamTrack>&& trackMoveIn)
{
    Ref track = WTF::move(trackMoveIn);
    ASSERT(!isStopped());
    if (!m_track)
        m_trackId = track->id();
    m_track = WTF::move(track);
}

void RTCRtpSender::replaceTrack(RefPtr<MediaStreamTrack>&& withTrackMoveIn, Ref<DeferredPromise>&& promiseMoveIn)
{
    RefPtr withTrack = WTF::move(withTrackMoveIn);
    Ref promise = WTF::move(promiseMoveIn);
    ALWAYS_LOG_IF(m_connection, LOGIDENTIFIER_SENDER, " with track: ", !!withTrack);

    if (withTrack && m_trackKind != withTrack->kind()) {
        promise->reject(ExceptionCode::TypeError);
        return;
    }

    if (!m_connection) {
        promise->reject(ExceptionCode::InvalidStateError);
        return;
    }

    protect(m_connection)->chainOperation(WTF::move(promise), [weakThis = WeakPtr { *this }, withTrack = WTF::move(withTrack)](Ref<DeferredPromise>&& promiseMoveIn) mutable {
        Ref promise = WTF::move(promiseMoveIn);
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        if (protectedThis->isStopped()) {
            promise->reject(ExceptionCode::InvalidStateError);
            return;
        }

        if (!protectedThis->m_backend->replaceTrack(*protectedThis, withTrack.get())) {
            promise->reject(ExceptionCode::InvalidModificationError);
            return;
        }

        RefPtr context = protectedThis->m_connection->scriptExecutionContext();
        if (!context)
            return;

        context->postTask([protectedThis = protectedThis.releaseNonNull(), withTrack = WTF::move(withTrack), promise = WTF::move(promise)](auto&) mutable {
            if (!protectedThis->m_connection || protectedThis->m_connection->isClosed())
                return;

            protectedThis->m_track = WTF::move(withTrack);
            promise->resolve();
        });
    });
}

RTCRtpSendParameters RTCRtpSender::getParameters()
{
    if (isStopped())
        return { };
    return m_backend->getParameters();
}

void RTCRtpSender::setParameters(RTCRtpSendParameters&& parameters, DOMPromiseDeferred<void>&& promise)
{
    if (isStopped()) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }

    // https://w3c.github.io/webrtc-pc/#dfn-setparameters-validation-steps
    if (m_trackKind == "audio"_s) {
        for (auto& encoding : borrow(parameters.encodings)) {
            encoding.scaleResolutionDownBy = { };
            encoding.maxFramerate = { };
            encoding.scalabilityMode = { };
        }
    } else {
        for (auto& encoding : borrow(parameters.encodings)) {
            if (!encoding.scaleResolutionDownBy)
                encoding.scaleResolutionDownBy = 1;
            else if (encoding.scaleResolutionDownBy < 1) {
                promise.reject(Exception { ExceptionCode::RangeError });
                return;
            }
            if (encoding.maxFramerate && encoding.maxFramerate < 0) {
                promise.reject(Exception { ExceptionCode::RangeError });
                return;
            }
        }
    }

    return m_backend->setParameters(parameters, WTF::move(promise));
}

ExceptionOr<void> RTCRtpSender::setStreams(const FixedVector<std::reference_wrapper<MediaStream>>& streams)
{
    return setMediaStreamIds(WTF::map(streams, [](auto& stream) -> String {
        return stream.get().id();
    }));
}

ExceptionOr<void> RTCRtpSender::setMediaStreamIds(const FixedVector<String>& streamIds)
{
    if (!m_connection || m_connection->isClosed() || isStopped())
        return Exception { ExceptionCode::InvalidStateError, "connection is closed"_s };
    m_backend->setMediaStreamIds(streamIds);
    return { };
}

void RTCRtpSender::getStats(Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    if (!m_connection) {
        promise->reject(ExceptionCode::InvalidStateError);
        return;
    }
    protect(m_connection)->getStats(*this, WTF::move(promise));
}

bool RTCRtpSender::isCreatedBy(const RTCPeerConnection& connection) const
{
    return &connection == m_connection.get();
}

std::optional<RTCRtpCapabilities> RTCRtpSender::getCapabilities(ScriptExecutionContext& context, const String& kind)
{
    return PeerConnectionBackend::senderCapabilities(context, kind);
}

RTCDTMFSender* RTCRtpSender::dtmf()
{
    if (!m_dtmfSender && m_connection && m_connection->scriptExecutionContext() && m_trackKind == "audio"_s)
        lazyInitialize(m_dtmfSender, RTCDTMFSender::create(*protect(m_connection->scriptExecutionContext()), *this, m_backend->createDTMFBackend()));

    return m_dtmfSender.get();
}

std::optional<RTCRtpTransceiverDirection> RTCRtpSender::currentTransceiverDirection() const
{
    if (!m_connection)
        return { };

    RTCRtpTransceiver* senderTransceiver = nullptr;
    for (auto& transceiver : m_connection->currentTransceivers()) {
        if (&transceiver->sender() == this) {
            senderTransceiver = transceiver.ptr();
            break;
        }
    }

    if (!senderTransceiver)
        return { };

    return senderTransceiver->currentDirection();
}

ExceptionOr<void> RTCRtpSender::setTransform(std::unique_ptr<RTCRtpTransform>&& transform)
{
    ALWAYS_LOG_IF(m_connection, LOGIDENTIFIER_SENDER);

    if (transform && m_transform && *transform == *m_transform)
        return { };
    if (!transform) {
        if (m_transform) {
            m_transform->detachFromSender(*this);
            m_transform = { };
        }
        return { };
    }

    if (transform->isAttached())
        return Exception { ExceptionCode::InvalidStateError, "transform is already in use"_s };

    transform->attachToSender(*this, m_transform.get());
    m_transform = WTF::move(transform);

    return { };
}

RefPtr<RTCRtpScriptTransform> RTCRtpSender::transform()
{
    if (!m_transform)
        return nullptr;
    return m_transform->internalTransform();
}

ExceptionOr<RTCEncodedStreams> RTCRtpSender::createEncodedStreams(ScriptExecutionContext& context)
{
    if (isStopped())
        return Exception { ExceptionCode::InvalidStateError };

    if (!m_encodedStreamProducer) {
        auto producerOrException = RTCEncodedStreamProducer::create(context);
        if (producerOrException.hasException())
            return producerOrException.releaseException();

        lazyInitialize(m_encodedStreamProducer, producerOrException.releaseReturnValue());
        m_encodedStreamProducer->start(m_backend->rtcRtpTransformBackend(), m_trackKind == "video"_s);
    }

    return m_encodedStreamProducer->streams();
}

std::unique_ptr<RTCDtlsTransportBackend> RTCRtpSender::dtlsTransportBackend()
{
    return m_backend->dtlsTransportBackend();
}

Ref<RTCRtpTransformBackend> RTCRtpSender::rtcRtpTransformBackend()
{
    return m_backend->rtcRtpTransformBackend();
}

#if !RELEASE_LOG_DISABLED
WTFLogChannel& RTCRtpSender::logChannel() const
{
    return LogWebRTC;
}
#endif

} // namespace WebCore

#endif // ENABLE(WEB_RTC)
