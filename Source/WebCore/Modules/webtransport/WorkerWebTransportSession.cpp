/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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
#include "WorkerWebTransportSession.h"

#include "Exception.h"
#include "ScriptExecutionContext.h"
#include "WebTransport.h"
#include "WebTransportConnectionInfo.h"
#include "WebTransportConnectionStats.h"
#include "WebTransportReceiveStreamStats.h"
#include "WebTransportSendStreamStats.h"
#include "WritableStreamSink.h"

#include <wtf/Borrow.h>

namespace WebCore {

Ref<WorkerWebTransportSession> WorkerWebTransportSession::create(ScriptExecutionContextIdentifier contextID, WebTransportSessionClient& client)
{
    ASSERT(!RunLoop::isMain());
    return adoptRef(*new WorkerWebTransportSession(contextID, client));
}

WorkerWebTransportSession::~WorkerWebTransportSession()
{
    m_workerThread = anyThreadLike;
}

WorkerWebTransportSession::WorkerWebTransportSession(ScriptExecutionContextIdentifier contextID, WebTransportSessionClient& client)
    : m_contextID(contextID)
    , m_client(client)
{
    ASSERT(!RunLoop::isMain());
}

void WorkerWebTransportSession::attachSession(Ref<WebTransportSession>&& session)
{
    ASSERT(!m_session);
    lazyInitialize(m_session, WTF::move(session));
}

void WorkerWebTransportSession::receiveDatagram(std::span<const uint8_t> span, bool withFin, std::optional<Exception>&& exception)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [vector = Vector<uint8_t> { span }, withFin, exception = WTF::move(exception), weakClient = m_client] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->receiveDatagram(borrow(vector)->span(), withFin, WTF::move(exception));
    });
}

void WorkerWebTransportSession::didFail(std::optional<uint32_t>&& code, String&& message)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [weakClient = m_client, code = WTF::move(code), message = WTF::move(message)] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->didFail(WTF::move(code), WTF::move(message));
    });
}

void WorkerWebTransportSession::didDrain()
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [weakClient = m_client] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->didDrain();
    });
}

void WorkerWebTransportSession::didUpdateMaxDatagramSize(uint32_t maxDatagramSize)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [weakClient = m_client, maxDatagramSize](auto&) mutable {
        RefPtr client = weakClient;
        if (!client)
            return;
        client->didUpdateMaxDatagramSize(maxDatagramSize);
    });
}

void WorkerWebTransportSession::receiveIncomingUnidirectionalStream(WebTransportStreamIdentifier identifier)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [identifier, weakClient = m_client] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->receiveIncomingUnidirectionalStream(identifier);
    });
}

void WorkerWebTransportSession::receiveBidirectionalStream(WebTransportStreamIdentifier identifier)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [identifier, weakClient = m_client] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->receiveBidirectionalStream(identifier);
    });
}

void WorkerWebTransportSession::streamReceiveBytes(WebTransportStreamIdentifier identifier, std::span<const uint8_t> data, bool withFin, std::optional<Exception>&& exception)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [identifier, data = Vector<uint8_t> { data }, withFin, exception = WTF::move(exception),  weakClient = m_client] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->streamReceiveBytes(identifier, borrow(data)->span(), withFin, WTF::move(exception));
    });
}

void WorkerWebTransportSession::streamReceiveError(WebTransportStreamIdentifier identifier, uint64_t errorCode)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [identifier, errorCode, weakClient = m_client] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->streamReceiveError(identifier, errorCode);
    });
}

void WorkerWebTransportSession::streamSendError(WebTransportStreamIdentifier identifier, uint64_t errorCode)
{
    ASSERT(RunLoop::isMain());
    ScriptExecutionContext::postTaskTo(m_contextID, [identifier, errorCode, weakClient = m_client] (auto&) mutable {
        RefPtr client = weakClient.get();
        if (!client)
            return;
        client->streamSendError(identifier, errorCode);
    });
}

Ref<WebTransportSessionInitializationPromise> WorkerWebTransportSession::initialize(ScriptExecutionContext& context, const URL& url, const WebTransportOptions& options, const Vector<KeyValuePair<String, String>>& additionalHeaders, const ClientOrigin& origin)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->initialize(context, url, options, additionalHeaders, origin);
    return WebTransportSessionInitializationPromise::createAndReject();
}

Ref<WebTransportSendPromise> WorkerWebTransportSession::sendDatagram(std::optional<WebTransportSendGroupIdentifier> identifier, std::span<const uint8_t> datagram)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->sendDatagram(identifier, datagram);
    return WebTransportSendPromise::createAndReject();
}

Ref<WebTransportStreamPromise> WorkerWebTransportSession::createOutgoingUnidirectionalStream()
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->createOutgoingUnidirectionalStream();
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportStreamPromise::createAndReject();
}

Ref<WebTransportStreamPromise> WorkerWebTransportSession::createBidirectionalStream()
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->createBidirectionalStream();
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportStreamPromise::createAndReject();
}

Ref<WebTransportSendPromise> WorkerWebTransportSession::streamSendBytes(WebTransportStreamIdentifier identifier, std::span<const uint8_t> bytes, bool withFin)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->streamSendBytes(identifier, bytes, withFin);
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportSendPromise::createAndReject();
}

Ref<WebTransportConnectionStatsPromise> WorkerWebTransportSession::getStats()
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->getStats();
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportConnectionStatsPromise::createAndReject();
}

Ref<WebTransportSendStreamStatsPromise> WorkerWebTransportSession::getSendStreamStats(WebTransportStreamIdentifier identifier)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->getSendStreamStats(identifier);
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportSendStreamStatsPromise::createAndReject();
}

Ref<WebTransportReceiveStreamStatsPromise> WorkerWebTransportSession::getReceiveStreamStats(WebTransportStreamIdentifier identifier)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->getReceiveStreamStats(identifier);
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportReceiveStreamStatsPromise::createAndReject();
}

Ref<WebTransportSendStreamStatsPromise> WorkerWebTransportSession::getSendGroupStats(WebTransportSendGroupIdentifier identifier)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->getSendGroupStats(identifier);
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportSendStreamStatsPromise::createAndReject();
}

Ref<WebTransportExportKeyingMaterialPromise> WorkerWebTransportSession::exportKeyingMaterial(std::span<const uint8_t> label, std::span<const uint8_t> context, uint32_t outputLength)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        return session->exportKeyingMaterial(label, context, outputLength);
    ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
    return WebTransportExportKeyingMaterialPromise::createAndReject();
}

void WorkerWebTransportSession::terminate(WebTransportSessionErrorCode code, UTF8CString&& reason)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->terminate(code, WTF::move(reason));
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

void WorkerWebTransportSession::cancelReceiveStream(WebTransportStreamIdentifier identifier, std::optional<WebTransportStreamErrorCode> errorCode)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->cancelReceiveStream(identifier, errorCode);
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

void WorkerWebTransportSession::cancelSendStream(WebTransportStreamIdentifier identifier, std::optional<WebTransportStreamErrorCode> errorCode)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->cancelSendStream(identifier, errorCode);
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

void WorkerWebTransportSession::destroyStream(WebTransportStreamIdentifier identifier, std::optional<WebTransportStreamErrorCode> errorCode)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->destroyStream(identifier, errorCode);
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

void WorkerWebTransportSession::datagramIncomingMaxAgeUpdated(std::optional<double> maxAge)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->datagramIncomingMaxAgeUpdated(maxAge);
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

void WorkerWebTransportSession::datagramOutgoingMaxAgeUpdated(std::optional<double> maxAge)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->datagramOutgoingMaxAgeUpdated(maxAge);
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

void WorkerWebTransportSession::incomingMaxBufferedDatagramsUpdated(uint32_t value)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->incomingMaxBufferedDatagramsUpdated(value);
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

void WorkerWebTransportSession::outgoingMaxBufferedDatagramsUpdated(uint32_t value)
{
    assertIsCurrent(m_workerThread);
    if (RefPtr session = m_session)
        session->outgoingMaxBufferedDatagramsUpdated(value);
    else
        ASSERT_NOT_REACHED_WITH_MESSAGE("Session should be set up before use then never removed.");
}

}
