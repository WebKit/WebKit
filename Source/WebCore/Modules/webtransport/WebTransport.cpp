/*
 * Copyright (C) 2023-2025 Apple Inc. All rights reserved.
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
#include "WebTransport.h"

#include "BufferSource.h"
#include "ContextDestructionObserverInlines.h"
#include "ContentSecurityPolicy.h"
#include "DatagramByteSource.h"
#include "DatagramSink.h"
#include "DatagramSource.h"
#include "DocumentInlines.h"
#include "EmptyClients.h"
#include "ExceptionOr.h"
#include "FetchHeaders.h"
#include "JSDOMConvertDictionary.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMException.h"
#include "JSDOMPromise.h"
#include "JSDOMPromiseDeferred.h"
#include "JSWebTransportBidirectionalStream.h"
#include "JSWebTransportCloseInfo.h"
#include "JSWebTransportConnectionStats.h"
#include "JSWebTransportSendStream.h"
#include "RFC8941.h"
#include "ReadableStream.h"
#include "ScriptExecutionContextInlines.h"
#include "SocketProvider.h"
#include "TaskSource.h"
#include "WebTransportBidirectionalStreamSource.h"
#include "WebTransportCloseInfo.h"
#include "WebTransportCongestionControl.h"
#include "WebTransportConnectionInfo.h"
#include "WebTransportConnectionStats.h"
#include "WebTransportDatagramDuplexStream.h"
#include "WebTransportDatagramsWritable.h"
#include "WebTransportError.h"
#include "WebTransportHeaderValidation.h"
#include "WebTransportOptions.h"
#include "WebTransportReceiveStream.h"
#include "WebTransportReceiveStreamByteSource.h"
#include "WebTransportReceiveStreamSource.h"
#include "WebTransportReliabilityMode.h"
#include "WebTransportSendGroup.h"
#include "WebTransportSendStream.h"
#include "WebTransportSendStreamOptions.h"
#include "WebTransportSendStreamSink.h"
#include "WebTransportSession.h"
#include "WorkerGlobalScope.h"
#include "WritableStream.h"
#include <JavaScriptCore/JSGlobalObject.h>
#include <wtf/Borrow.h>
#include <wtf/CompletionHandler.h>
#include <wtf/RunLoop.h>

namespace WebCore {

ExceptionOr<Ref<WebTransport>> WebTransport::create(ScriptExecutionContext& context, String&& url, WebTransportOptions&& options)
{
    URL parsedURL(WTF::move(url).releaseImpl());
    if (!parsedURL.isValid() || !parsedURL.protocolIs("https"_s) || parsedURL.hasFragmentIdentifier())
        return Exception { ExceptionCode::SyntaxError };

    bool dedicated = !options.allowPooling;
    if (!dedicated && !options.serverCertificateHashes.isEmpty())
        return Exception { ExceptionCode::NotSupportedError };

    HashSet<String> uniqueProtocols;
    Vector<String> escapedProtocols(ReserveCapacityTag { }, options.protocols.size());
    for (auto& protocol : borrow(options.protocols)) {
        auto escapedProtocol = RFC8941::escapeString(protocol);
        if (!escapedProtocol || escapedProtocol->isEmpty() || escapedProtocol->length() > 512)
            return Exception { ExceptionCode::SyntaxError };

        if (!uniqueProtocols.add(*escapedProtocol).isNewEntry)
            return Exception { ExceptionCode::SyntaxError };
        escapedProtocols.append(WTF::move(*escapedProtocol));
    }
    options.protocols = WTF::move(escapedProtocols);

    // https://w3c.github.io/webtransport/#dom-webtransportoptions-headers
    Vector<KeyValuePair<String, String>> additionalHeaders;
    if (options.headersInit) {
        auto validatedHeaders = validateAndNormalizeWebTransportHeaders(*options.headersInit);
        if (validatedHeaders.hasException())
            return validatedHeaders.releaseException();
        additionalHeaders = validatedHeaders.releaseReturnValue();
    }

    auto* globalObject = context.globalObject();
    if (!globalObject) {
        ASSERT_NOT_REACHED();
        return Exception { ExceptionCode::InvalidStateError };
    }
    auto& domGlobalObject = *downcast<JSDOMGlobalObject>(globalObject);

    auto bidirectionalStreamSource = WebTransportBidirectionalStreamSource::create();
    auto incomingBidirectionalStreams = ReadableStream::create(domGlobalObject, bidirectionalStreamSource.copyRef());
    if (incomingBidirectionalStreams.hasException())
        return incomingBidirectionalStreams.releaseException();

    auto receiveStreamSource = WebTransportReceiveStreamSource::createIncomingStreamsSource();
    auto incomingUnidirectionalStreams = ReadableStream::create(domGlobalObject, receiveStreamSource.copyRef());
    if (incomingUnidirectionalStreams.hasException())
        return incomingUnidirectionalStreams.releaseException();

    RefPtr<DatagramSource> datagramSource;
    RefPtr<ReadableStream> incomingDatagrams;
    if (options.datagramsReadableType) {
        Ref datagramByteSource = DatagramByteSource::create();
        ReadableByteStreamController::PullAlgorithm pullAlgorithm = [datagramByteSource](auto& globalObject, auto&& controller) {
            auto [promise, deferred] = createPromiseAndWrapper(globalObject);
            datagramByteSource->pull(globalObject, controller, WTF::move(deferred));
            return promise;
        };

        ReadableByteStreamController::CancelAlgorithm cancelAlgorithm = [datagramByteSource](auto& globalObject, auto&&, auto&&) {
            auto [promise, deferred] = createPromiseAndWrapper(globalObject);
            datagramByteSource->cancel(WTF::move(deferred));
            return promise;
        };

        incomingDatagrams = ReadableStream::createReadableByteStream(domGlobalObject, WTF::move(pullAlgorithm), WTF::move(cancelAlgorithm), {
            .isSourceReachableFromOpaqueRoot = ReadableStream::IsSourceReachableFromOpaqueRoot::Yes
        });
        datagramSource = WTF::move(datagramByteSource);
    } else {
        Ref datagramDefaultSource = DatagramDefaultSource::create();
        constexpr double highWaterMark { 0 };
        auto readableOrException = ReadableStream::create(domGlobalObject, datagramDefaultSource.copyRef(), highWaterMark);
        if (readableOrException.hasException())
            return readableOrException.releaseException();
        incomingDatagrams = readableOrException.releaseReturnValue();
        datagramSource = WTF::move(datagramDefaultSource);
    }

    auto datagrams = WebTransportDatagramDuplexStream::create(incomingDatagrams.releaseNonNull());

    Ref transport = adoptRef(*new WebTransport(context, domGlobalObject, incomingBidirectionalStreams.releaseReturnValue(), incomingUnidirectionalStreams.releaseReturnValue(), options, WTF::move(datagrams), datagramSource.releaseNonNull(), WTF::move(receiveStreamSource), WTF::move(bidirectionalStreamSource), WTF::move(parsedURL), WTF::move(additionalHeaders)));
    transport->suspendIfNeeded();
    return transport;
}

static ClientOrigin clientOrigin(ScriptExecutionContext& context)
{
    if (RefPtr scope = dynamicDowncast<WorkerGlobalScope>(context))
        return scope->clientOrigin();
    return downcast<Document>(context).clientOrigin();
}

// FIXME: Rename SocketProvider to NetworkProvider or something to reflect that it provides a little more than just simple sockets. SocketAndTransportProvider?

WebTransport::WebTransport(ScriptExecutionContext& context, JSDOMGlobalObject& globalObject, Ref<ReadableStream>&& incomingBidirectionalStreams, Ref<ReadableStream>&& incomingUnidirectionalStreams, const WebTransportOptions& options, Ref<WebTransportDatagramDuplexStream>&& datagrams, Ref<DatagramSource>&& datagramSource, Ref<WebTransportReceiveStreamSource>&& receiveStreamSource, Ref<WebTransportBidirectionalStreamSource>&& bidirectionalStreamSource, URL&& url, Vector<KeyValuePair<String, String>>&& additionalHeaders)
    : ActiveDOMObject(&context)
    , m_incomingBidirectionalStreams(WTF::move(incomingBidirectionalStreams))
    , m_incomingUnidirectionalStreams(WTF::move(incomingUnidirectionalStreams))
    , m_ready(createPromiseAndWrapper(globalObject))
    , m_congestionControl(options.congestionControl)
    , m_anticipatedConcurrentIncomingUnidirectionalStreams(options.anticipatedConcurrentIncomingUnidirectionalStreams)
    , m_anticipatedConcurrentIncomingBidirectionalStreams(options.anticipatedConcurrentIncomingBidirectionalStreams)
    , m_closed(createPromiseAndWrapper(globalObject))
    , m_draining(createPromiseAndWrapper(globalObject))
    , m_datagrams(WTF::move(datagrams))
    , m_session(context.socketProvider() ? protect(context.socketProvider())->createWebTransportSession(context, *this) : emptySocketProvider()->createWebTransportSession(context, *this))
    , m_datagramSource(WTF::move(datagramSource))
    , m_receiveStreamSource(WTF::move(receiveStreamSource))
    , m_bidirectionalStreamSource(WTF::move(bidirectionalStreamSource))
{
    m_datagrams->attachTo(*this);
    m_datagramSource->setTransport(*this);
    context.enqueueTaskWhenSettled(m_session->initialize(context, url, options, additionalHeaders, WebCore::clientOrigin(context)), WebCore::TaskSource::Networking, [weakThis = ThreadSafeWeakPtr { *this }](auto&& info) mutable {
        RefPtr strongThis = weakThis.get();
        if (!strongThis)
            return;
        if (strongThis->m_state != State::Connecting)
            return;
        if (!info)
            return strongThis->cleanupWithSessionError();
        strongThis->m_protocol = WTF::move(info->protocol);
        strongThis->m_reliability = info->reliabilityMode;
        HTTPHeaderMap headerMap;
        for (auto& header : borrow(info->responseHeaders))
            headerMap.add(header.key, header.value);
        Ref responseHeaders = FetchHeaders::create(FetchHeaders::Guard::Immutable);
        // Fill under a response guard so forbidden response header names are dropped.
        // https://fetch.spec.whatwg.org/#forbidden-response-header-name
        responseHeaders->filterAndFill(headerMap, FetchHeaders::Guard::Response);
        lazyInitialize(strongThis->m_responseHeaders, WTF::move(responseHeaders));
        strongThis->m_state = State::Connected;
        protect(strongThis->m_ready.second)->resolve();
    });
}

WebTransport::~WebTransport() = default;

bool WebTransport::virtualHasPendingActivity() const
{
    // https://www.w3.org/TR/webtransport/#web-transport-gc
    return m_state == State::Connecting || m_state == State::Connected;
}

void WebTransport::suspend(ReasonForSuspension why)
{
    if (why == ReasonForSuspension::BackForwardCache)
        cleanupContext();
}

void WebTransport::receiveDatagram(std::span<const uint8_t> datagram, bool withFin, std::optional<Exception>&& exception)
{
    if (m_state == State::Closed || m_state == State::Failed)
        return;

    // A burst delivered inline evicts itself, since IPC dispatch runs many messages per turn with no microtask checkpoint.
    queueTaskKeepingObjectAlive(*this, TaskSource::Networking, [datagram = Vector(datagram), withFin, exception = WTF::move(exception)](auto& transport) mutable {
        transport.m_datagramSource->receiveDatagram(borrow(datagram)->span(), withFin, WTF::move(exception));
    });
}

void WebTransport::receiveIncomingUnidirectionalStream(WebTransportStreamIdentifier identifier)
{
    if (m_state == State::Closed || m_state == State::Failed)
        return;

    RefPtr context = scriptExecutionContext();
    if (!context)
        return;
    auto* globalObject = context->globalObject();
    if (!globalObject)
        return;

    auto& jsDOMGlobalObject = *downcast<JSDOMGlobalObject>(globalObject);

    JSC::JSLockHolder lock(jsDOMGlobalObject.vm());

    Ref incomingStream = WebTransportReceiveStreamByteSource::create(*this, identifier);
    auto stream = WebTransportReceiveStream::create(identifier, m_session, jsDOMGlobalObject, incomingStream.copyRef());
    if (stream.hasException())
        return;
    Ref receiveStream = stream.releaseReturnValue();
    incomingStream->setStream(receiveStream.get());
    bool received = m_receiveStreamSource->receiveIncomingStream(jsDOMGlobalObject, receiveStream);
    if (received) {
        m_receiveStreams.add(receiveStream);
        ASSERT(!m_readStreamSources.contains(identifier));
        m_readStreamSources.add(identifier, WTF::move(incomingStream));
    } else
        m_session->destroyStream(identifier, std::nullopt);
}

static ExceptionOr<Ref<WebTransportBidirectionalStream>> createBidirectionalStream(WebTransport& transport, WebTransportSession& session, JSDOMGlobalObject& globalObject, Ref<WebTransportSendStreamSink>&& sink, Ref<WebTransportReceiveStreamByteSource>&& source, const WebTransportSendStreamOptions& options)
{
    auto identifier = sink->identifier();

    JSC::JSLockHolder lock(globalObject.vm());

    auto sendStream = WebTransportSendStream::create(transport, globalObject, WTF::move(sink), options);
    if (sendStream.hasException())
        return sendStream.releaseException();
    auto receiveStream = WebTransportReceiveStream::create(identifier, session, globalObject, WTF::move(source));
    if (receiveStream.hasException())
        return receiveStream.releaseException();
    return WebTransportBidirectionalStream::create(receiveStream.releaseReturnValue(), sendStream.releaseReturnValue());
}

void WebTransport::receiveBidirectionalStream(WebTransportStreamIdentifier identifier)
{
    if (m_state == State::Closed || m_state == State::Failed)
        return;

    RefPtr context = scriptExecutionContext();
    if (!context)
        return;
    auto* globalObject = context->globalObject();
    if (!globalObject)
        return;

    Ref sink = WebTransportSendStreamSink::create(*this, identifier);
    auto& jsDOMGlobalObject = *downcast<JSDOMGlobalObject>(globalObject);

    JSC::JSLockHolder lock(jsDOMGlobalObject.vm());

    Ref incomingStream = WebTransportReceiveStreamByteSource::create(*this, identifier);
    auto stream = WebCore::createBidirectionalStream(*this, m_session, jsDOMGlobalObject, sink.copyRef(), incomingStream.copyRef(), WebTransportSendStreamOptions { });
    if (stream.hasException())
        return;
    Ref bidiStream = stream.releaseReturnValue();
    incomingStream->setStream(bidiStream->readable());
    sink->setStream(bidiStream->writable());
    bool received = m_bidirectionalStreamSource->receiveIncomingStream(jsDOMGlobalObject, bidiStream);
    if (received) {
        m_sendStreams.add(bidiStream->writable());
        m_receiveStreams.add(bidiStream->readable());
        ASSERT(!m_readStreamSources.contains(identifier));
        m_readStreamSources.add(identifier, WTF::move(incomingStream));
        ASSERT(!m_sendStreamSinks.contains(identifier));
        m_sendStreamSinks.add(identifier, WTF::move(sink));
    } else
        m_session->destroyStream(identifier, std::nullopt);
}

void WebTransport::streamReceiveBytes(WebTransportStreamIdentifier identifier, std::span<const uint8_t> span, bool withFin, std::optional<Exception>&& exception)
{
    if (m_state == State::Closed || m_state == State::Failed)
        return;

    ASSERT(m_readStreamSources.contains(identifier));
    if (RefPtr source = m_readStreamSources.get(identifier))
        source->receiveBytes(span, withFin, WTF::move(exception));
}

void WebTransport::streamReceiveError(WebTransportStreamIdentifier identifier, uint64_t errorCode)
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;
    auto* globalObject = context->globalObject();
    if (!globalObject)
        return;

    if (RefPtr source = m_readStreamSources.get(identifier)) {
        auto& jsDOMGlobalObject = *downcast<JSDOMGlobalObject>(globalObject);
        auto error = WebTransportError::create(WebTransportErrorOptions {
            WebTransportErrorSource::Stream,
            static_cast<unsigned>(errorCode)
        });
        auto jsError = [&] {
            JSC::JSLockHolder lock(jsDOMGlobalObject.vm());
            return toJS(globalObject, &jsDOMGlobalObject, error.get());
        }();
        source->receiveError(jsDOMGlobalObject, jsError);
    }
}

void WebTransport::streamSendError(WebTransportStreamIdentifier identifier, uint64_t errorCode)
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;
    auto* globalObject = context->globalObject();
    if (!globalObject)
        return;

    if (RefPtr sink = m_sendStreamSinks.get(identifier)) {
        auto& jsDOMGlobalObject = *downcast<JSDOMGlobalObject>(globalObject);
        auto error = WebTransportError::create(WebTransportErrorOptions {
            WebTransportErrorSource::Stream,
            static_cast<unsigned>(errorCode)
        });
        auto jsError = [&] {
            JSC::JSLockHolder lock(jsDOMGlobalObject.vm());
            return toJS(globalObject, &jsDOMGlobalObject, error.get());
        }();
        sink->sendError(jsDOMGlobalObject, jsError);
    }
}

void WebTransport::getStats(ScriptExecutionContext& context, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    if (m_state == State::Failed)
        return promise->reject(ExceptionCode::InvalidStateError);

    context.enqueueTaskWhenSettled(m_session->getStats(), WebCore::TaskSource::Networking, [promise = WTF::move(promise)] (auto&& stats) mutable {
        if (!stats)
            return promise->reject(ExceptionCode::InvalidStateError);
        promise->resolve<IDLDictionary<WebTransportConnectionStats>>(*stats);
    });
}

void WebTransport::exportKeyingMaterial(ScriptExecutionContext& scriptExecutionContext, BufferSource&& label, BufferSource&& context, uint32_t outputLength, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    // https://www.w3.org/TR/webtransport/#dom-webtransport-exportkeyingmaterial
    size_t labelLength = label.byteLength();
    if (labelLength > 255)
        return promise->reject(ExceptionCode::RangeError);

    size_t contextLength = context.byteLength();
    if (contextLength > 255)
        return promise->reject(ExceptionCode::RangeError);

    if (!outputLength || outputLength > 4096)
        return promise->reject(ExceptionCode::RangeError);

    if (m_state == State::Closed || m_state == State::Failed)
        return promise->reject(ExceptionCode::InvalidStateError);

    scriptExecutionContext.enqueueTaskWhenSettled(m_session->exportKeyingMaterial(label.span(), context.span(), outputLength), WebCore::TaskSource::Networking, [promise = WTF::move(promise)] (auto&& keyingMaterial) mutable {
        if (keyingMaterial)
            fulfillPromiseWithUint8ArrayFromSpan(WTF::move(promise), borrow(*keyingMaterial)->span());
        else
            promise->reject(ExceptionCode::InvalidStateError);
    });
}

DOMPromise& WebTransport::ready()
{
    return m_ready.first.get();
}

WebTransportReliabilityMode WebTransport::reliability()
{
    return m_reliability;
}

WebTransportCongestionControl WebTransport::congestionControl()
{
    return m_congestionControl;
}

std::optional<uint16_t> WebTransport::anticipatedConcurrentIncomingUnidirectionalStreams()
{
    return m_anticipatedConcurrentIncomingUnidirectionalStreams;
}

void WebTransport::setAnticipatedConcurrentIncomingUnidirectionalStreams(std::optional<uint16_t> value)
{
    m_anticipatedConcurrentIncomingUnidirectionalStreams = value;
}

std::optional<uint16_t> WebTransport::anticipatedConcurrentIncomingBidirectionalStreams()
{
    return m_anticipatedConcurrentIncomingBidirectionalStreams;
}

void WebTransport::setAnticipatedConcurrentIncomingBidirectionalStreams(std::optional<uint16_t> value)
{
    m_anticipatedConcurrentIncomingBidirectionalStreams = value;
}

String& WebTransport::protocol()
{
    return m_protocol;
}

FetchHeaders* WebTransport::responseHeaders()
{
    return m_responseHeaders.get();
}

bool WebTransport::supportsReliableOnly()
{
    return true;
}

DOMPromise& WebTransport::closed()
{
    return m_closed.first.get();
}

DOMPromise& WebTransport::draining()
{
    return m_draining.first.get();
}

static UTF8CString trimToValidUTF8Length1024(UTF8CString&& string)
{
    if (string.length() > 1024)
        string = UTF8CString { string.span().first(1024) };
    else
        return WTF::move(string);

    while (true) {
        if (!string.length())
            return WTF::move(string);
        auto decoded = String::fromUTF8(string.span());
        if (!decoded)
            string = UTF8CString { string.span().first(string.length() - 1) };
        else
            return WTF::move(string);
    }
}

void WebTransport::cleanupWithSessionError()
{
    cleanup(WebTransportError::create(WebTransportErrorOptions {
        WebTransportErrorSource::Session,
        std::nullopt
    }), std::nullopt);
}

void WebTransport::cleanupContext()
{
    // https://www.w3.org/TR/webtransport/#web-transport-context-cleanup-steps
    // Use a suspendable event-loop task, not postTask: postTask would run during back/forward cache entry
    // (frame detached, null global object) and drop the rejection; this instead runs on resume.
    if (m_state == State::Connected) {
        m_state = State::Failed;
        m_session->terminate(0, { });
        queueTaskKeepingObjectAlive(*this, TaskSource::Networking, [](auto& transport) {
            transport.cleanupWithSessionError();
        });
    }
    if (m_state == State::Connecting)
        m_state = State::Failed;
}

void WebTransport::close(WebTransportCloseInfo&& closeInfo)
{
    // https://www.w3.org/TR/webtransport/#dom-webtransport-close
    if (m_state == State::Closed || m_state == State::Failed)
        return;
    if (m_state == State::Connecting)
        return cleanupWithSessionError();
    m_session->terminate(closeInfo.closeCode, trimToValidUTF8Length1024(makeUTF8CString(StringView { closeInfo.reason }.left(1024))));
    cleanup(DOMException::create(ExceptionCode::AbortError), WTF::move(closeInfo));
}

void WebTransport::cleanup(Ref<DOMException>&& exceptionMoveIn, std::optional<WebTransportCloseInfo>&& closeInfo)
{
    const Ref exception = WTF::move(exceptionMoveIn);
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;
    auto* globalObject = context->globalObject();
    if (!globalObject)
        return;

    auto& jsDOMGlobalObject = *dynamicDowncast<JSDOMGlobalObject>(globalObject);

    auto jsException = [&] {
        JSC::JSLockHolder lock(jsDOMGlobalObject.vm());
        return toJS(&jsDOMGlobalObject, &jsDOMGlobalObject, exception.get());
    } ();

    // https://www.w3.org/TR/webtransport/#webtransport-cleanup
    m_bidirectionalStreamSource->stopReceivingIncomingStreams();
    m_receiveStreamSource->stopReceivingIncomingStreams();

    std::exchange(m_sendStreams, { });
    auto sendStreamSinks = std::exchange(m_sendStreamSinks, { });
    for (auto& sink : borrow(sendStreamSinks).values())
        sink->sendError(jsDOMGlobalObject, jsException);

    std::exchange(m_receiveStreams, { });
    auto readStreamSources = std::exchange(m_readStreamSources, { });
    for (auto& source : borrow(readStreamSources).values())
        source->receiveError(jsDOMGlobalObject, jsException);

    if (closeInfo) {
        m_state = State::Closed;
        // FIXME: The six Safer CPP warnings here and elsewhere in this file are due to the lack of
        // support for const std::pair holding const smart pointers: rdar://155857105.
        protect(m_closed.second)->resolve<IDLDictionary<WebTransportCloseInfo>>(*closeInfo);
        if (protect(m_incomingBidirectionalStreams)->state() == ReadableStream::State::Readable)
            m_bidirectionalStreamSource->close();
        if (protect(m_incomingUnidirectionalStreams)->state() == ReadableStream::State::Readable)
            m_receiveStreamSource->close();
        if (m_datagrams->readable().state() == ReadableStream::State::Readable)
            m_datagramSource->close();
        for (Ref datagramsWritable : std::exchange(m_datagramsWritables, { }))
            datagramsWritable->closeIfPossible();
    } else {
        m_state = State::Failed;
        protect(m_closed.second)->rejectWithCallback([&](JSDOMGlobalObject&) {
            return jsException;
        });
        protect(m_ready.second)->rejectWithCallback([&](JSDOMGlobalObject&) {
            return jsException;
        });
        m_bidirectionalStreamSource->error(jsDOMGlobalObject, jsException);
        m_receiveStreamSource->error(jsDOMGlobalObject, jsException);
        m_datagramSource->error(jsDOMGlobalObject, jsException);
        for (Ref datagramsWritable : std::exchange(m_datagramsWritables, { }))
            datagramsWritable->errorIfPossible(jsDOMGlobalObject, jsException);
    }
}

void WebTransport::datagramsWritableCreated(WebTransportDatagramsWritable& writable)
{
    m_datagramsWritables.add(writable);
}

WebTransportDatagramDuplexStream& WebTransport::datagrams()
{
    return m_datagrams.get();
}

void WebTransport::createBidirectionalStream(ScriptExecutionContext& context, WebTransportSendStreamOptions&& options, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    // https://www.w3.org/TR/webtransport/#dom-webtransport-createbidirectionalstream
    if (m_state == State::Closed || m_state == State::Failed)
        return promise->reject(ExceptionCode::InvalidStateError);

    context.enqueueTaskWhenSettled(m_session->createBidirectionalStream(), WebCore::TaskSource::Networking, [
        promise = WTF::move(promise),
        context = WeakPtr { context },
        protectedThis = Ref { *this },
        options = WTF::move(options)
    ] (auto&& identifier) mutable {
        if (!identifier)
            return promise->reject(ExceptionCode::InvalidStateError);
        if (!context)
            return promise->reject(ExceptionCode::InvalidStateError);
        auto* globalObject = protect(context)->globalObject();
        if (!globalObject)
            return promise->reject(ExceptionCode::InvalidStateError);

        Ref sink = WebTransportSendStreamSink::create(protectedThis.get(), *identifier);
        auto& jsDOMGlobalObject = *downcast<JSDOMGlobalObject>(globalObject);
        Ref incomingStream = WebTransportReceiveStreamByteSource::create(protectedThis.get(), *identifier);
        auto stream = WebCore::createBidirectionalStream(protectedThis, protectedThis->m_session, jsDOMGlobalObject, sink.copyRef(), incomingStream.copyRef(), options);
        if (stream.hasException())
            return promise->reject(stream.releaseException());
        Ref bidiStream = stream.releaseReturnValue();
        incomingStream->setStream(bidiStream->readable());
        sink->setStream(bidiStream->writable());
        protectedThis->m_sendStreams.add(bidiStream->writable());
        protectedThis->m_receiveStreams.add(bidiStream->readable());
        ASSERT(!protectedThis->m_readStreamSources.get(*identifier));
        protectedThis->m_readStreamSources.add(*identifier, WTF::move(incomingStream));
        ASSERT(!protectedThis->m_sendStreamSinks.contains(*identifier));
        protectedThis->m_sendStreamSinks.add(*identifier, WTF::move(sink));
        promise->resolveWithNewlyCreated<IDLInterface<WebTransportBidirectionalStream>>(WTF::move(bidiStream));
    });
}

ReadableStream& WebTransport::incomingBidirectionalStreams()
{
    return m_incomingBidirectionalStreams.get();
}

void WebTransport::createUnidirectionalStream(ScriptExecutionContext& context, WebTransportSendStreamOptions&& options, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    // https://www.w3.org/TR/webtransport/#dom-webtransport-createunidirectionalstream
    if (m_state == State::Closed || m_state == State::Failed)
        return promise->reject(ExceptionCode::InvalidStateError);

    context.enqueueTaskWhenSettled(m_session->createOutgoingUnidirectionalStream(), WebCore::TaskSource::Networking, [
        promise = WTF::move(promise),
        context = WeakPtr { context },
        protectedThis = Ref { *this },
        options = WTF::move(options)
    ] (auto&& identifier) mutable {
        if (!identifier)
            return promise->reject(ExceptionCode::InvalidStateError);
        if (!context)
            return promise->reject(ExceptionCode::InvalidStateError);
        auto* globalObject = protect(context)->globalObject();
        if (!globalObject)
            return promise->reject(ExceptionCode::InvalidStateError);

        Ref sink = WebTransportSendStreamSink::create(protectedThis.get(), *identifier);
        auto& jsDOMGlobalObject = *downcast<JSDOMGlobalObject>(globalObject);
        auto stream = [&] {
            JSC::JSLockHolder lock(jsDOMGlobalObject.vm());
            return WebTransportSendStream::create(protectedThis, jsDOMGlobalObject, sink.copyRef(), options);
        } ();
        if (stream.hasException())
            return promise->reject(stream.releaseException());
        Ref sendStream = stream.releaseReturnValue();
        sink->setStream(sendStream.get());
        protectedThis->m_sendStreams.add(sendStream);
        ASSERT(!protectedThis->m_sendStreamSinks.contains(*identifier));
        protectedThis->m_sendStreamSinks.add(*identifier, WTF::move(sink));
        promise->resolveWithNewlyCreated<IDLInterface<WebTransportSendStream>>(WTF::move(sendStream));
    });
}

ReadableStream& WebTransport::incomingUnidirectionalStreams()
{
    return m_incomingUnidirectionalStreams.get();
}

Ref<WebTransportSendGroup> WebTransport::createSendGroup()
{
    return WebTransportSendGroup::create(*this);
}

void WebTransport::didFail(std::optional<uint32_t>&& code, String&& message)
{
    if (code) {
        WebTransportCloseInfo closeInfo {
            .closeCode = code.value_or(0),
            .reason = message
        };
        cleanup(WebTransportError::create(WebTransportErrorOptions {
            WebTransportErrorSource::Session,
            code
        }), WTF::move(closeInfo));
    } else
        cleanupWithSessionError();
}

void WebTransport::didDrain()
{
    if (m_state == State::Closed || m_state == State::Failed)
        return;
    m_state = State::Draining;
    protect(m_draining.second)->resolve();
}

void WebTransport::didUpdateMaxDatagramSize(uint32_t maxDatagramSize)
{
    m_datagrams->setMaxDatagramSize(maxDatagramSize);
}

void WebTransport::sendStreamClosed(WebTransportStreamIdentifier identifier)
{
    if (RefPtr sink = m_sendStreamSinks.take(identifier)) {
        if (RefPtr stream = sink->stream())
            m_sendStreams.remove(*stream);
    }
}

void WebTransport::receiveStreamClosed(WebTransportStreamIdentifier identifier)
{
    if (RefPtr source = m_readStreamSources.take(identifier)) {
        if (RefPtr stream = source->stream())
            m_receiveStreams.remove(*stream);
    }
}

} // namespace WebCore
