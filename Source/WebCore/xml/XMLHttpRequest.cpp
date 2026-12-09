/*
 *  Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 *  Copyright (C) 2005-2007 Alexey Proskuryakov <ap@webkit.org>
 *  Copyright (C) 2007, 2008 Julien Chaffraix <jchaffraix@webkit.org>
 *  Copyright (C) 2008, 2011 Google Inc. All rights reserved.
 *  Copyright (C) 2012 Intel Corporation
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "config.h"
#include "XMLHttpRequest.h"

#include "Blob.h"
#include "CachedResourceRequestInitiatorTypes.h"
#include "CommonAtomStrings.h"
#include "ContentSecurityPolicy.h"
#include "ContextDestructionObserverInlines.h"
#include "CrossOriginAccessControl.h"
#include "DOMFormData.h"
#include "Event.h"
#include "EventNames.h"
#include "EventTargetInlines.h"
#include "File.h"
#include "HTMLDocument.h"
#include "HTMLIFrameElement.h"
#include "HTTPHeaderNames.h"
#include "HTTPHeaderValues.h"
#include "HTTPParsers.h"
#include "InspectorInstrumentation.h"
#include "JSDOMBinding.h"
#include "JSValueInWrappedObjectInlines.h"
#include "LocalDOMWindow.h"
#include "MIMEType.h"
#include "MIMETypeRegistry.h"
#include "MemoryCache.h"
#include "ResourceError.h"
#include "ResourceRequest.h"
#include "ScriptExecutionContext.h"
#include "ScriptExecutionContextInlines.h"
#include "ScriptTrackingPrivacyCategory.h"
#include "SecurityOriginPolicy.h"
#include "Settings.h"
#include "StringAdaptors.h"
#include "TextResourceDecoder.h"
#include "ThreadableLoader.h"
#include "URLSearchParams.h"
#include "XMLDocument.h"
#include "XMLHttpRequestProgressEvent.h"
#include "XMLHttpRequestProgressEventThrottle.h"
#include "XMLHttpRequestUpload.h"
#include "WebCoreOpaqueRootInlines.h"
#include "markup.h"
#include <JavaScriptCore/ArrayBuffer.h>
#include <JavaScriptCore/ArrayBufferView.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSLock.h>
#include <wtf/Borrow.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(XMLHttpRequest);

// Histogram enum to see when we can deprecate xhr.send(ArrayBuffer).
enum XMLHttpRequestSendArrayBufferOrView {
    XMLHttpRequestSendArrayBuffer,
    XMLHttpRequestSendArrayBufferView,
    XMLHttpRequestSendArrayBufferOrViewMax,
};

static void replaceCharsetInMediaTypeIfNeeded(String& mediaType)
{
    auto mimeType = MIMEType::parse(mediaType);
    if (!mimeType || mimeType->charset().isEmpty() || equalIgnoringASCIICase(mimeType->charset(), "UTF-8"_s))
        return;

    mimeType->setCharset("UTF-8"_s);
    mediaType = mimeType->serialize();
}

static void logConsoleError(ScriptExecutionContext* context, const String& message, MessageSource source = MessageSource::JS)
{
    if (!context)
        return;
    // FIXME: It's not good to report the bad usage without indicating what source line it came from.
    // We should pass additional parameters so we can tell the console where the mistake occurred.
    context->addConsoleMessage(source, MessageLevel::Error, message);
}

Ref<XMLHttpRequest> XMLHttpRequest::create(ScriptExecutionContext& context)
{
    auto xmlHttpRequest = adoptRef(*new XMLHttpRequest(context));
    xmlHttpRequest->suspendIfNeeded();
    return xmlHttpRequest;
}

XMLHttpRequest::XMLHttpRequest(ScriptExecutionContext& context)
    : ActiveDOMObject(&context)
    , m_progressEventThrottle(makeUniqueRef<XMLHttpRequestProgressEventThrottle>(*this))
    , m_timeoutTimer(*this, &XMLHttpRequest::timeoutTimerFired)
{
}

XMLHttpRequest::~XMLHttpRequest() = default;

ScriptExecutionContext* XMLHttpRequest::scriptExecutionContext() const
{
    return ActiveDOMObject::scriptExecutionContext();
}

Document* XMLHttpRequest::document() const
{
    return dynamicDowncast<Document>(scriptExecutionContext());
}

SecurityOrigin* XMLHttpRequest::securityOrigin() const
{
    return scriptExecutionContext()->securityOrigin();
}

ExceptionOr<OwnedString> XMLHttpRequest::responseText()
{
    if (responseType() != ResponseType::EmptyString && responseType() != ResponseType::Text)
        return Exception { ExceptionCode::InvalidStateError };
    return OwnedString { responseTextIgnoringResponseType() };
}

void XMLHttpRequest::didCacheResponse()
{
    ASSERT(doneWithoutErrors());
    m_responseCacheIsValid = true;
    m_responseBuilder.clear();
}

ExceptionOr<RefPtr<Document>> XMLHttpRequest::responseXML()
{
    ASSERT(scriptExecutionContext()->isDocument());

    if (responseType() != ResponseType::EmptyString && responseType() != ResponseType::Document)
        return Exception { ExceptionCode::InvalidStateError };

    if (!doneWithoutErrors())
        return nullptr;

    if (m_hasResponseDocument && !m_responseDocument) {
        // The document died. Its wrapper was kept alive by every JS wrapper of this request, so
        // they all died too, and nothing in JS referenced the document or any of its nodes (which
        // would have kept it alive). JS reached this request again through an event's target.
        // Before GC DOM, this object owned the document; parse it again from the response, which
        // no JS can tell apart from the old one, except for changes JS had made to it. The response
        // text is gone once the response attribute cached it, as before.
        m_hasResponseDocument = false;
        if (m_responseCacheIsValid)
            return nullptr;
        m_createdDocument = false;
    }

    if (!m_createdDocument) {
        GCKeepAliveRef document = downcast<Document>(*scriptExecutionContext());

        auto mimeType = responseMIMEType();
        bool isHTML = mimeType == "text/html"_s;
        bool isXML = MIMETypeRegistry::isXMLMIMEType(mimeType);

        m_createdDocument = true;
        m_responseDocument = nullptr;
        m_responseDocumentWrapper.clear();

        // The W3C spec requires the final MIME type to be some valid XML type, or text/html.
        // If it is text/html, then the responseType of "document" must have been supplied explicitly.
        if ((m_response.isInHTTPFamily() && !isXML && !isHTML)
            || (isHTML && responseType() == ResponseType::EmptyString))
            return nullptr;

        RefPtr<Document> responseDocument;
        if (isHTML)
            responseDocument = HTMLDocument::create(document, m_response.url(), document->securityOriginPolicy());
        else
            responseDocument = XMLDocument::create(document, m_response.url(), document->securityOriginPolicy());
        responseDocument->overrideLastModified(m_response.lastModified());
        responseDocument->overrideMIMEType(mimeType);
        responseDocument->setMarkupUnsafe(m_responseBuilder.toStringPreserveCapacity(), { });
        if (m_decoder)
            responseDocument->setDecoder(m_decoder.copyRef());

        if (!isHTML && !responseDocument->wellFormed())
            return nullptr;

        m_responseDocument = *responseDocument;
        m_hasResponseDocument = true;
        return responseDocument;
    }

    return RefPtr { m_responseDocument.get() };
}

void XMLHttpRequest::keepResponseDocumentAlive(JSC::JSGlobalObject& lexicalGlobalObject, const JSC::JSCell& owner, JSC::JSValue documentWrapper)
{
    // A wrapper from any world will do: marking it adds the document's opaque root, which keeps the
    // document's wrappers in the other worlds alive too.
    if (!m_responseDocumentWrapper)
        m_responseDocumentWrapper.set(lexicalGlobalObject, &owner, documentWrapper);
}

Ref<Blob> XMLHttpRequest::createResponseBlob()
{
    ASSERT(responseType() == ResponseType::Blob);
    ASSERT(doneWithoutErrors());

    // FIXME: We just received the data from NetworkProcess, and are sending it back. This is inefficient.
    Vector<uint8_t> data;
    if (m_binaryResponseBuilder)
        data = m_binaryResponseBuilder.takeBuffer()->extractData();
    return Blob::create(protect(scriptExecutionContext()).get(), WTF::move(data), responseMIMEType(FinalMIMEType::Yes)); // responseMIMEType defaults to text/xml which may be incorrect.
}

RefPtr<ArrayBuffer> XMLHttpRequest::createResponseArrayBuffer()
{
    ASSERT(responseType() == ResponseType::Arraybuffer);
    ASSERT(doneWithoutErrors());

    return m_binaryResponseBuilder.takeBufferAsArrayBuffer();
}

ExceptionOr<void> XMLHttpRequest::setTimeout(unsigned timeout)
{
    if (Ref context = *scriptExecutionContext(); context->isDocument() && !m_async) {
        logConsoleError(context.ptr(), "XMLHttpRequest.timeout cannot be set for synchronous HTTP(S) requests made from the window context."_s);
        return Exception { ExceptionCode::InvalidAccessError };
    }
    m_timeoutMilliseconds = timeout;
    if (!m_timeoutTimer.isActive())
        return { };

    // If timeout is zero, we should use the default network timeout. But we disabled it so let's mimic it with a 60 seconds timeout value.
    Seconds interval = Seconds { m_timeoutMilliseconds ? m_timeoutMilliseconds / 1000. : 60. } - (MonotonicTime::now() - m_sendingTime);
    m_timeoutTimer.startOneShot(std::max(interval, 0_s));
    return { };
}

ExceptionOr<void> XMLHttpRequest::setResponseType(ResponseType type)
{
    Ref context = *scriptExecutionContext();
    if (!context->isDocument() && type == ResponseType::Document)
        return { };

    if (readyState() >= LOADING)
        return Exception { ExceptionCode::InvalidStateError };

    // Newer functionality is not available to synchronous requests in window contexts, as a spec-mandated
    // attempt to discourage synchronous XHR use. responseType is one such piece of functionality.
    // We'll only disable this functionality for HTTP(S) requests since sync requests for local protocols
    // such as file: and data: still make sense to allow.
    if (!m_async && context->isDocument() && m_url.url().protocolIsInHTTPFamily()) {
        logConsoleError(context.ptr(), "XMLHttpRequest.responseType cannot be changed for synchronous HTTP(S) requests made from the window context."_s);
        return Exception { ExceptionCode::InvalidAccessError };
    }

    m_responseType = type;
    return { };
}

String XMLHttpRequest::responseURL() const
{
    URL responseURL(m_response.url());
    responseURL.removeFragmentIdentifier();

    return responseURL.string();
}

XMLHttpRequestUpload& XMLHttpRequest::upload()
{
    Locker locker { m_gcLock };
    if (!m_upload)
        lazyInitialize(m_upload, makeUniqueWithoutRefCountedCheck<XMLHttpRequestUpload>(*this));
    return *m_upload;
}

void XMLHttpRequest::changeState(State newState)
{
    if (readyState() != newState) {
        // Setting the readyState to DONE could get the wrapper collected before we get a chance to fire the JS
        // events in callReadyStateChangeListener() below so we extend the lifetime of the JS wrapper until the
        // of this scope.
        auto eventFiringActivity = makePendingActivity(*this);

        m_readyState = newState;
        if (readyState() == DONE) {
            // The XHR object itself holds on to the responseText, and
            // thus has extra cost even independent of any
            // responseText or responseXML objects it has handed
            // out. But it is protected from GC while loading, so this
            // can't be recouped until the load is done, so only
            // report the extra cost at that point.
            if (RefPtr context = scriptExecutionContext()) {
                JSC::VM& vm = context->vm();
                JSC::JSLockHolder lock(vm);
                vm.heap.reportExtraMemoryAllocated(static_cast<JSCell*>(nullptr), memoryCost());
            }
        }
        callReadyStateChangeListener();
    }
}

void XMLHttpRequest::callReadyStateChangeListener()
{
    if (!scriptExecutionContext())
        return;

    // Check whether sending load and loadend events before sending readystatechange event, as it may change m_error/m_readyState values.
    bool shouldSendLoadEvent = (readyState() == DONE && !m_error);

    if (m_async || (readyState() <= OPENED || readyState() == DONE)) {
        m_progressEventThrottle->dispatchReadyStateChangeEvent(Event::create(eventNames().readystatechangeEvent, Event::CanBubble::No, Event::IsCancelable::No),
            readyState() == DONE ? FlushProgressEvent : DoNotFlushProgressEvent);
    }

    if (shouldSendLoadEvent) {
        m_progressEventThrottle->dispatchProgressEvent(eventNames().loadEvent);
        m_progressEventThrottle->dispatchProgressEvent(eventNames().loadendEvent);
    }
}

ExceptionOr<void> XMLHttpRequest::setWithCredentials(bool value)
{
    if (readyState() > OPENED || m_sendFlag)
        return Exception { ExceptionCode::InvalidStateError };

    m_includeCredentials = value;
    return { };
}

ExceptionOr<void> XMLHttpRequest::open(const String& method, const String& url)
{
    // If the async argument is omitted, set async to true.
    return open(method, protect(scriptExecutionContext())->encodingParseURL(url), true);
}

ExceptionOr<void> XMLHttpRequest::open(const String& method, const URL& url, bool async)
{
    Ref context = *scriptExecutionContext();
    GCKeepAlivePtr contextDocument = dynamicDowncast<Document>(context);
    if (contextDocument && !contextDocument->isFullyActive())
        return Exception { ExceptionCode::InvalidStateError, "Document is not fully active"_s };

    if (!isValidHTTPToken(method))
        return Exception { ExceptionCode::SyntaxError };

    if (isForbiddenMethod(method))
        return Exception { ExceptionCode::SecurityError };

    if (!url.isValid())
        return Exception { ExceptionCode::SyntaxError };

    if (!async && contextDocument) {
        // Newer functionality is not available to synchronous requests in window contexts, as a spec-mandated
        // attempt to discourage synchronous XHR use. responseType is one such piece of functionality.
        // We'll only disable this functionality for HTTP(S) requests since sync requests for local protocols
        // such as file: and data: still make sense to allow.
        if (url.protocolIsInHTTPFamily() && responseType() != ResponseType::EmptyString) {
            logConsoleError(contextDocument.get(), "Synchronous HTTP(S) requests made from the window context cannot have XMLHttpRequest.responseType set."_s);
            return Exception { ExceptionCode::InvalidAccessError };
        }

        // Similarly, timeouts are disabled for synchronous requests as well.
        if (m_timeoutMilliseconds > 0) {
            logConsoleError(contextDocument.get(), "Synchronous XMLHttpRequests must not have a timeout value set."_s);
            return Exception { ExceptionCode::InvalidAccessError };
        }
    }

    if (!internalAbort())
        return { };

    m_sendFlag = false;
    m_uploadListenerFlag = false;
    m_method = normalizeHTTPMethod(method);
    m_error = false;
    m_uploadComplete = false;

    // clear stuff from possible previous load
    clearResponse();
    clearRequest();

    auto newURL = url;
    protect(context->contentSecurityPolicy())->upgradeInsecureRequestIfNeeded(newURL, ContentSecurityPolicy::InsecureRequestType::Load);
    m_url = { WTF::move(newURL), context->topOrigin().data() };

    m_async = async;

    ASSERT(!m_loadingActivity);

    changeState(OPENED);

    return { };
}

ExceptionOr<void> XMLHttpRequest::open(const String& method, const String& url, bool async, const String& user, const String& password)
{
    auto urlWithCredentials = protect(scriptExecutionContext())->encodingParseURL(url);
    if (!user.isNull())
        urlWithCredentials.setUser(user);
    if (!password.isNull())
        urlWithCredentials.setPassword(password);

    return open(method, urlWithCredentials, async);
}

std::optional<ExceptionOr<void>> XMLHttpRequest::prepareToSend()
{
    // A return value other than std::nullopt means we should not try to send, and we should return that value to the caller.
    // std::nullopt means we are ready to send and should continue with the send algorithm.

    if (!scriptExecutionContext())
        return ExceptionOr<void> { };

    Ref context = *scriptExecutionContext();
    RefPtr contextDocument = dynamicDowncast<Document>(context);
    if (contextDocument && contextDocument->shouldIgnoreSyncXHRs()) {
        logConsoleError(contextDocument.get(), makeString("Ignoring XMLHttpRequest.send() call for '"_s, m_url.url().string(), "' because the maximum number of synchronous failures was reached."_s));
        return ExceptionOr<void> { };
    }

    if (readyState() != OPENED || m_sendFlag)
        return ExceptionOr<void> { Exception { ExceptionCode::InvalidStateError } };
    ASSERT(!m_loadingActivity);

    // FIXME: Convert this to check the isolated world's Content Security Policy once webkit.org/b/104520 is solved.
    std::optional<TextPosition> sourcePosition;
    if (contextDocument)
        sourcePosition = contextDocument->currentParserSourcePosition();

    if (!context->shouldBypassMainWorldContentSecurityPolicy() && !protect(context->contentSecurityPolicy())->allowConnectToSource(m_url, WTF::move(sourcePosition))) {
        if (!m_async)
            return ExceptionOr<void> { Exception { ExceptionCode::NetworkError } };
        m_sendFlag = true;
        queueNetworkError();
        return ExceptionOr<void> { };
    }

    m_error = false;
    return std::nullopt;
}

ExceptionOr<void> XMLHttpRequest::send(std::optional<SendTypes>&& sendType)
{
    InspectorInstrumentation::willSendXMLHttpRequest(protect(scriptExecutionContext()).get(), url().string());
    m_userGestureToken = UserGestureIndicator::currentUserGesture();

    if (!sendType)
        return send();

    return WTF::switchOn(WTF::move(*sendType),
        [this](auto&& sendType) -> ExceptionOr<void> { return send(WTF::move(sendType)); }
    );
}

ExceptionOr<void> XMLHttpRequest::send(Ref<Document>&& document)
{
    if (auto result = prepareToSend())
        return WTF::move(result.value());

    if (m_method != "GET"_s && m_method != "HEAD"_s) {
        if (!m_requestHeaders.contains(HTTPHeaderName::ContentType))
            m_requestHeaders.set(HTTPHeaderName::ContentType, document->isHTMLDocument() ? "text/html;charset=UTF-8"_s : "application/xml;charset=UTF-8"_s);
        else {
            String contentType = m_requestHeaders.get(HTTPHeaderName::ContentType);
            replaceCharsetInMediaTypeIfNeeded(contentType);
            m_requestHeaders.set(HTTPHeaderName::ContentType, contentType);
        }

        // FIXME: According to XMLHttpRequest Level 2, this should use the Document.innerHTML algorithm
        // from the HTML5 specification to serialize the document.

        // https://xhr.spec.whatwg.org/#dom-xmlhttprequest-send Step 4.2.
        auto serialized = serializeFragment(document, SerializedNodes::SubtreeIncludingNode);
        auto encoded = utf8Bytes(serialized);
        m_requestEntityBody = FormData::create(WTF::move(encoded));
        Locker locker { m_gcLock };
        if (m_upload)
            m_requestEntityBody->setAlwaysStream(true);
    }

    return createRequest();
}

ExceptionOr<void> XMLHttpRequest::send(String&& body)
{
    if (auto result = prepareToSend())
        return WTF::move(result.value());

    if (body.isNull())
        return createRequest();

    return sendStringData(WTF::move(body), HTTPHeaderValues::textPlainContentType());
}

ExceptionOr<void> XMLHttpRequest::send(Ref<Blob>&& body)
{
    if (auto result = prepareToSend())
        return WTF::move(result.value());

    if (m_method != "GET"_s && m_method != "HEAD"_s) {
        if (!m_url.url().protocolIsInHTTPFamily()) {
            // FIXME: We would like to support posting Blobs to non-http URLs (e.g. custom URL schemes)
            // but because of the architecture of blob-handling that will require a fair amount of work.

            ASCIILiteral consoleMessage { "POST of a Blob to non-HTTP protocols in XMLHttpRequest.send() is currently unsupported."_s };
            protect(scriptExecutionContext())->addConsoleMessage(MessageSource::JS, MessageLevel::Warning, consoleMessage);

            return createRequest();
        }

        if (!m_requestHeaders.contains(HTTPHeaderName::ContentType)) {
            const String& blobType = body->type();
            if (!blobType.isEmpty() && MIMEType::parse(blobType))
                m_requestHeaders.set(HTTPHeaderName::ContentType, blobType);
        }

        m_requestEntityBody = FormData::create();
        protect(*m_requestEntityBody)->appendBlob(body->url());
    }

    return createRequest();
}

ExceptionOr<void> XMLHttpRequest::send(Ref<URLSearchParams>&& params)
{
    if (auto result = prepareToSend())
        return WTF::move(result.value());

    return sendStringData(params->toString(), HTTPHeaderValues::formURLEncodedContentType());
}

// https://xhr.spec.whatwg.org/#dom-xmlhttprequest-send steps 3 and 4, for bodies that are serialized to a UTF-8 string.
ExceptionOr<void> XMLHttpRequest::sendStringData(String&& body, const String& defaultContentType)
{
    if (m_method != "GET"_s && m_method != "HEAD"_s) {
        String contentType = m_requestHeaders.get(HTTPHeaderName::ContentType);
        if (contentType.isNull())
            m_requestHeaders.set(HTTPHeaderName::ContentType, defaultContentType);
        else {
            replaceCharsetInMediaTypeIfNeeded(contentType);
            m_requestHeaders.set(HTTPHeaderName::ContentType, contentType);
        }

        m_requestEntityBody = FormData::create(utf8Bytes(body));
        Locker locker { m_gcLock };
        if (m_upload)
            m_requestEntityBody->setAlwaysStream(true);
    }

    return createRequest();
}

ExceptionOr<void> XMLHttpRequest::send(Ref<DOMFormData>&& body)
{
    if (auto result = prepareToSend())
        return WTF::move(result.value());

    if (m_method != "GET"_s && m_method != "HEAD"_s) {
        m_requestEntityBody = FormData::createMultiPart(body);
        if (!m_requestHeaders.contains(HTTPHeaderName::ContentType))
            m_requestHeaders.set(HTTPHeaderName::ContentType, makeString("multipart/form-data; boundary="_s, m_requestEntityBody->boundary()));
    }

    return createRequest();
}

ExceptionOr<void> XMLHttpRequest::send(Ref<ArrayBuffer>&& body)
{
    ASCIILiteral consoleMessage { "ArrayBuffer is deprecated in XMLHttpRequest.send(). Use ArrayBufferView instead."_s };
    protect(scriptExecutionContext())->addConsoleMessage(MessageSource::JS, MessageLevel::Warning, consoleMessage);
    return sendBytesData(body->span());
}

ExceptionOr<void> XMLHttpRequest::send(Ref<ArrayBufferView>&& body)
{
    return sendBytesData(body->span());
}

ExceptionOr<void> XMLHttpRequest::sendBytesData(std::span<const uint8_t> data)
{
    if (auto result = prepareToSend())
        return WTF::move(result.value());

    if (m_method != "GET"_s && m_method != "HEAD"_s) {
        m_requestEntityBody = FormData::create(data);
        Locker locker { m_gcLock };
        if (m_upload)
            m_requestEntityBody->setAlwaysStream(true);
    }

    return createRequest();
}

ExceptionOr<void> XMLHttpRequest::createRequest()
{
    // Only GET request is supported for blob URL.
    if (!m_async && m_url.url().protocolIsBlob() && m_method != "GET"_s) {
        m_url.clear();
        return Exception { ExceptionCode::NetworkError };
    }

    {
        Locker locker { m_gcLock };
        if (m_async && m_requestEntityBody && m_upload && m_upload->hasEventListeners())
            m_uploadListenerFlag = true;
    }
    ResourceRequest request(URL { m_url });
    request.setRequester(ResourceRequestRequester::XHR);
    Ref context = *scriptExecutionContext();
    request.setInitiatorIdentifier(context->resourceRequestIdentifier());
    request.setHTTPMethod(m_method);

    if (m_requestEntityBody) {
        ASSERT(m_method != "GET"_s);
        ASSERT(m_method != "HEAD"_s);
        request.setHTTPBody(WTF::move(m_requestEntityBody));
    }

    if (!m_requestHeaders.isEmpty())
        request.setHTTPHeaderFields(m_requestHeaders);

    ThreadableLoaderOptions options;
    options.sendLoadCallbacks = SendCallbackPolicy::SendCallbacks;
    // The presence of upload event listeners forces us to use preflighting because POSTing to an URL that does not
    // permit cross origin requests should look exactly like POSTing to an URL that does not respond at all.
    options.preflightPolicy = m_uploadListenerFlag ? PreflightPolicy::Force : PreflightPolicy::Consider;
    options.credentials = m_includeCredentials ? FetchOptions::Credentials::Include : FetchOptions::Credentials::SameOrigin;
    options.mode = FetchOptions::Mode::Cors;
    options.contentSecurityPolicyEnforcement = context->shouldBypassMainWorldContentSecurityPolicy() ? ContentSecurityPolicyEnforcement::DoNotEnforce : ContentSecurityPolicyEnforcement::EnforceConnectSrcDirective;
    options.initiatorType = cachedResourceRequestInitiatorTypes().xmlhttprequest;
    options.sameOriginDataURLFlag = SameOriginDataURLFlag::Set;
    options.filteringPolicy = ResponseFilteringPolicy::Enable;
    options.contentEncodingSniffingPolicy = ContentEncodingSniffingPolicy::Disable;

    if (m_timeoutMilliseconds) {
        if (!m_async)
            request.setTimeoutInterval(m_timeoutMilliseconds / 1000.0);
        else {
            request.setTimeoutInterval(std::numeric_limits<double>::infinity());
            m_sendingTime = MonotonicTime::now();
            m_timeoutTimer.startOneShot(1_ms * m_timeoutMilliseconds);
        }
    }

    m_exceptionCode = std::nullopt;
    m_error = false;
    m_uploadComplete = !request.httpBody();
    m_sendFlag = true;

    if (m_async) {
        m_progressEventThrottle->dispatchProgressEvent(eventNames().loadstartEvent);
        if (!m_uploadComplete && m_uploadListenerFlag) {
            RefPtr upload = [&] {
                Locker locker { m_gcLock };
                return m_upload.get();
            }();
            upload->dispatchProgressEvent(eventNames().loadstartEvent, 0, protect(request.httpBody())->lengthInBytes());
        }
        if (readyState() != OPENED || !m_sendFlag || m_loadingActivity || m_errorTaskCancellationGroup.hasPendingTask())
            return { };

        // ThreadableLoader::create can return null here, for example if we're no longer attached to a page or if a content blocker blocks the load.
        // This is true while running onunload handlers.
        // FIXME: Maybe we need to be able to send XMLHttpRequests from onunload, <http://bugs.webkit.org/show_bug.cgi?id=10904>.
        auto loader = ThreadableLoader::create(context, *this, WTF::move(request), options);
        if (loader)
            m_loadingActivity = LoadingActivity { Ref { *this }, loader.releaseNonNull() };

        // Either loader is null or some error was synchronously sent to us.
        ASSERT(m_loadingActivity || m_errorTaskCancellationGroup.hasPendingTask() || !m_sendFlag);
    } else {
        if (auto* document = dynamicDowncast<Document>(context)) {
            if (!PermissionsPolicy::isFeatureEnabled(PermissionsPolicy::Feature::SyncXHR, *document))
                return Exception { ExceptionCode::NetworkError };
        }

        request.setShouldBlockThirdPartyStorage(context->shouldBlockThirdPartyStorage());
        InspectorInstrumentation::willLoadXHRSynchronously(context.ptr());
        ThreadableLoader::loadResourceSynchronously(context, WTF::move(request), *this, options);
        InspectorInstrumentation::didLoadXHRSynchronously(context.ptr());
    }

    if (m_exceptionCode)
        return Exception { m_exceptionCode.value() };
    if (m_error)
        return Exception { ExceptionCode::NetworkError };
    return { };
}

void XMLHttpRequest::abort()
{
    Ref<XMLHttpRequest> protectedThis(*this);

    if (!internalAbort())
        return;

    clearResponse();

    m_requestHeaders.clear();
    if ((readyState() == OPENED && m_sendFlag) || readyState() == HEADERS_RECEIVED || readyState() == LOADING) {
        ASSERT(!m_loadingActivity);
        m_sendFlag = false;
        changeState(DONE);
        dispatchErrorEvents(eventNames().abortEvent);
    }
    if (readyState() == DONE)
        m_readyState = UNSENT;
}

bool XMLHttpRequest::internalAbort()
{
    m_error = true;

    m_receivedLength = 0;

    m_decoder = nullptr;
    m_errorTaskCancellationGroup.cancel();

    m_timeoutTimer.stop();

    if (!m_loadingActivity)
        return true;

    // Cancelling m_loadingActivity may trigger a window.onload callback which can call open() on the same xhr.
    // This would create internalAbort reentrant call.
    // m_loadingActivity is set to std::nullopt before being cancelled to exit early in any reentrant internalAbort() call.
    auto loadingActivity = std::exchange(m_loadingActivity, std::nullopt);
    protect(loadingActivity->loader)->cancel();

    // If window.onload callback calls open() and send() on the same xhr, m_loadingActivity is now set to a new value,
    // or a network error is queued for the new request if it failed right away.
    // The function calling internalAbort() should abort to let the open() and send() calls continue properly.
    // We ask the function calling internalAbort() to exit by returning false.
    // Save this information to a local variable since we are going to drop protection.
    bool newLoadStarted = m_loadingActivity || m_errorTaskCancellationGroup.hasPendingTask();

    return !newLoadStarted;
}

void XMLHttpRequest::clearResponse()
{
    m_response = ResourceResponse();
    clearResponseBuffers();
}

void XMLHttpRequest::clearResponseBuffers()
{
    m_responseBuilder.clear();
    m_createdDocument = false;
    m_hasResponseDocument = false;
    m_responseDocument = nullptr;
    m_responseDocumentWrapper.clear();
    m_binaryResponseBuilder.reset();
    m_responseCacheIsValid = false;
    m_allResponseHeaders = { };
}

void XMLHttpRequest::clearRequest()
{
    m_requestHeaders.clear();
    m_requestEntityBody = nullptr;
    m_url.clear();
}

void XMLHttpRequest::genericError()
{
    clearResponse();
    clearRequest();
    m_sendFlag = false;
    m_error = true;

    changeState(DONE);
}

void XMLHttpRequest::networkError()
{
    bool wasAsync = m_async;
    genericError();
    dispatchErrorEvents(eventNames().errorEvent);
    if (!wasAsync || !m_sendFlag)
        internalAbort();
}

void XMLHttpRequest::queueNetworkError()
{
    ASSERT(m_async);
    ASSERT(m_sendFlag);

    m_timeoutTimer.stop();
    queueCancellableTaskKeepingObjectAlive(*this, TaskSource::Networking, m_errorTaskCancellationGroup, [](auto& xhr) {
        xhr.networkError();
    });
}

void XMLHttpRequest::abortError()
{
    genericError();
    dispatchErrorEvents(eventNames().abortEvent);
}

size_t XMLHttpRequest::memoryCost() const
{
    if (readyState() != DONE)
        return 0;

    // Text responses are decoded into m_responseBuilder, binary ones (arraybuffer / blob) are
    // accumulated in m_binaryResponseBuilder. Only one of the two is populated for a given
    // response type.
    return m_responseBuilder.length() * 2 + m_binaryResponseBuilder.size();
}

ExceptionOr<void> XMLHttpRequest::overrideMimeType(const String& mimeType)
{
    if (readyState() == LOADING || readyState() == DONE)
        return Exception { ExceptionCode::InvalidStateError };

    m_mimeTypeOverride = "application/octet-stream"_s;
    if (MIMEType::parse(mimeType))
        m_mimeTypeOverride = mimeType;

    return { };
}

ExceptionOr<void> XMLHttpRequest::setRequestHeader(const String& name, const String& value)
{
    if (readyState() != OPENED || m_sendFlag)
        return Exception { ExceptionCode::InvalidStateError };

    String normalizedValue = value.trim(isASCIIWhitespaceWithoutFF<char16_t>);
    if (!isValidHTTPToken(name) || !isValidHTTPHeaderValue(normalizedValue))
        return Exception { ExceptionCode::SyntaxError };

    if (isForbiddenHeader(name, normalizedValue)) {
        logConsoleError(protect(scriptExecutionContext()).get(), makeString("Refused to set unsafe header \""_s, name, '"'), MessageSource::Security);
        return { };
    }

    m_requestHeaders.add(name, normalizedValue);
    return { };
}

String XMLHttpRequest::getAllResponseHeaders() const
{
    if (readyState() < HEADERS_RECEIVED || m_error)
        return emptyString();

    if (!m_allResponseHeaders) {
        auto headers = WTF::map(m_response.httpHeaderFields(), [](auto& header) {
            return std::make_pair(header.key, header.value);
        });

        std::ranges::sort(headers, [](auto& x, auto& y) {
            unsigned xLength = x.first.length();
            unsigned yLength = y.first.length();
            unsigned commonLength = std::min(xLength, yLength);
            for (unsigned i = 0; i < commonLength; ++i) {
                auto xCharacter = toASCIIUpper(x.first[i]);
                auto yCharacter = toASCIIUpper(y.first[i]);
                if (xCharacter != yCharacter)
                    return xCharacter < yCharacter;
            }
            return xLength < yLength;
        });

        StringBuilder stringBuilder;
        for (auto& header : borrow(headers))
            stringBuilder.append(asASCIILowercase(header.first), ": "_s, header.second, "\r\n"_s);

        m_allResponseHeaders = stringBuilder.toString();
    }

    return m_allResponseHeaders;
}

String XMLHttpRequest::getResponseHeader(const String& name) const
{
    if (readyState() < HEADERS_RECEIVED || m_error)
        return String();

    return m_response.httpHeaderField(name);
}

String XMLHttpRequest::responseMIMEType(FinalMIMEType finalMIMEType) const
{
    String contentType = m_mimeTypeOverride;
    if (contentType.isEmpty()) {
        // Same logic as externalEntityMimeTypeAllowed() in XMLDocumentParserLibxml2.cpp. Keep them in sync.
        if (m_response.isInHTTPFamily())
            contentType = m_response.httpHeaderField(HTTPHeaderName::ContentType);
        else
            contentType = m_response.mimeType();
    }
    if (auto mimeType = MIMEType::parse(contentType))
        return finalMIMEType == FinalMIMEType::Yes ? mimeType->serialize() : mimeType->essence();
    return "text/xml"_s;
}

int XMLHttpRequest::status() const
{
    if (readyState() == UNSENT || readyState() == OPENED || m_error)
        return 0;

    return m_response.httpStatusCode();
}

String XMLHttpRequest::statusText() const
{
    if (readyState() == UNSENT || readyState() == OPENED || m_error)
        return String();

    return m_response.httpStatusText();
}

void XMLHttpRequest::handleCancellation()
{
    m_exceptionCode = ExceptionCode::AbortError;
    queueCancellableTaskKeepingObjectAlive(*this, TaskSource::Networking, m_errorTaskCancellationGroup, [](auto& xhr) {
        xhr.abortError();
    });
}

void XMLHttpRequest::didFail(std::optional<ScriptExecutionContextIdentifier>, const ResourceError& error)
{
    // If we are already in an error state, for instance we called abort(), bail out early.
    if (m_error)
        return;

    bool wasAbortedByClient = false;
    if (auto* document = this->document()) {
        if (auto* window = document->window())
            wasAbortedByClient = window->isStopping();
    }

    // The XHR specification says we should only fire an abort event if the cancelation was requested by the client.
    if (wasAbortedByClient && error.isCancellation()) {
        handleCancellation();
        return;
    }

    // In case of worker sync timeouts.
    if (error.isTimeout()) {
        didReachTimeout();
        return;
    }

    // In case didFail is called synchronously on an asynchronous XHR call, let's dispatch network error asynchronously
    if (m_async && m_sendFlag && !m_loadingActivity) {
        queueNetworkError();
        return;
    }
    m_exceptionCode = ExceptionCode::NetworkError;
    networkError();
}

void XMLHttpRequest::didFinishLoading(ScriptExecutionContextIdentifier, std::optional<ResourceLoaderIdentifier>, const NetworkLoadMetrics&)
{
    Ref protectedThis { *this };

    if (m_error)
        return;

    // Make sure that didSendData() was called at least one before marking the load as complete
    // so that a progress events get fired on m_upload.
    if (m_uploadListenerFlag) {
        if (RefPtr requestEntityBody = m_requestEntityBody; requestEntityBody && !m_wasDidSendDataCalledForTotalBytes) {
            auto bodyLength = requestEntityBody->lengthInBytes();
            didSendData(bodyLength, bodyLength);
        }
    }

    if (readyState() < HEADERS_RECEIVED)
        changeState(HEADERS_RECEIVED);

    if (RefPtr decoder = m_decoder)
        m_responseBuilder.append(decoder->flush());

    m_responseBuilder.shrinkToFit();

    m_loadingActivity = std::nullopt;
    m_url.clear();

    m_sendFlag = false;
    changeState(DONE);
    m_decoder = nullptr;

    m_timeoutTimer.stop();
}

void XMLHttpRequest::didSendData(unsigned long long bytesSent, unsigned long long totalBytesToBeSent)
{
    RefPtr upload = [&] {
        Locker locker { m_gcLock };
        return m_upload.get();
    }();
    if (!upload)
        return;

    if (m_uploadListenerFlag)
        upload->dispatchProgressEvent(eventNames().progressEvent, bytesSent, totalBytesToBeSent);

    if (bytesSent == totalBytesToBeSent && !m_uploadComplete) {
        m_wasDidSendDataCalledForTotalBytes = true;
        m_uploadComplete = true;
        if (m_uploadListenerFlag) {
            upload->dispatchProgressEvent(eventNames().loadEvent, bytesSent, totalBytesToBeSent);
            upload->dispatchProgressEvent(eventNames().loadendEvent, bytesSent, totalBytesToBeSent);
        }
    }
}

void XMLHttpRequest::didReceiveResponse(ScriptExecutionContextIdentifier, std::optional<ResourceLoaderIdentifier>, const ResourceResponse& response)
{
    m_response = response;
}

NODELETE static inline bool shouldDecodeResponse(XMLHttpRequest::ResponseType type)
{
    switch (type) {
    case XMLHttpRequest::ResponseType::EmptyString:
    case XMLHttpRequest::ResponseType::Document:
    case XMLHttpRequest::ResponseType::Json:
    case XMLHttpRequest::ResponseType::Text:
        return true;
    case XMLHttpRequest::ResponseType::Arraybuffer:
    case XMLHttpRequest::ResponseType::Blob:
        return false;
    }
    ASSERT_NOT_REACHED();
    return true;
}

// https://xhr.spec.whatwg.org/#final-charset
PAL::TextEncoding XMLHttpRequest::finalResponseCharset() const
{
    // The charset of the response MIME type, if any, is overridden by the charset of the override MIME type.
    StringView label = m_response.textEncodingName();

    if (!m_mimeTypeOverride.isEmpty()) {
        StringView overrideResponseCharset = extractCharsetFromMediaType(m_mimeTypeOverride);
        if (!overrideResponseCharset.isEmpty())
            label = overrideResponseCharset;
    }

    return PAL::TextEncoding(label);
}

Ref<TextResourceDecoder> XMLHttpRequest::createDecoder() const
{
    if (responseType() == ResponseType::Json)
        return TextResourceDecoder::createUTF8();

    PAL::TextEncoding finalResponseCharset = this->finalResponseCharset();
    if (finalResponseCharset.isValid())
        return TextResourceDecoder::create(TextResourceDecoder::ContentType::PlainText, finalResponseCharset);

    switch (responseType()) {
    case ResponseType::EmptyString:
        if (MIMETypeRegistry::isXMLMIMEType(responseMIMEType())) {
            Ref decoder = TextResourceDecoder::create(TextResourceDecoder::ContentType::XML);
            // Don't stop on encoding errors, unlike it is done for other kinds of XML resources. This matches the behavior of previous WebKit versions, Firefox and Opera.
            decoder->useLenientXMLDecoding();
            return decoder;
        }
        [[fallthrough]];
    case ResponseType::Text:
        return TextResourceDecoder::create(TextResourceDecoder::ContentType::PlainText, PAL::UTF8Encoding());
    case ResponseType::Document: {
        if (responseMIMEType() == "text/html"_s)
            return TextResourceDecoder::create(TextResourceDecoder::ContentType::HTML, PAL::UTF8Encoding());
        Ref decoder = TextResourceDecoder::create(TextResourceDecoder::ContentType::XML);
        // Don't stop on encoding errors, unlike it is done for other kinds of XML resources. This matches the behavior of previous WebKit versions, Firefox and Opera.
        decoder->useLenientXMLDecoding();
        return decoder;
    }
    case ResponseType::Arraybuffer:
    case ResponseType::Blob:
    case ResponseType::Json:
        ASSERT_NOT_REACHED();
        break;
    }
    return TextResourceDecoder::create(TextResourceDecoder::ContentType::PlainText, PAL::UTF8Encoding());
}

void XMLHttpRequest::didReceiveData(const SharedBuffer& buffer)
{
    if (m_error)
        return;

    if (readyState() < HEADERS_RECEIVED)
        changeState(HEADERS_RECEIVED);

    bool useDecoder = shouldDecodeResponse(responseType());

    if (useDecoder && !m_decoder)
        m_decoder = createDecoder();

    if (buffer.isEmpty())
        return;

    if (useDecoder)
        m_responseBuilder.append(protect(*m_decoder)->decode(buffer.span()));
    else {
        // Buffer binary data.
        m_binaryResponseBuilder.append(buffer);
    }

    if (!m_error) {
        m_receivedLength += buffer.size();

        if (readyState() != LOADING)
            changeState(LOADING);
        else {
            // Firefox calls readyStateChanged every time it receives data, 4449442
            callReadyStateChangeListener();
        }

        long long expectedLength = m_response.expectedContentLength();
        bool lengthComputable = expectedLength > 0 && m_receivedLength <= expectedLength;
        unsigned long long total = lengthComputable ? expectedLength : 0;
        m_progressEventThrottle->updateProgress(m_async, lengthComputable, m_receivedLength, total);
    }
}

void XMLHttpRequest::dispatchEvent(Event& event)
{
    RELEASE_ASSERT(!scriptExecutionContext()->activeDOMObjectsAreSuspended());

    if (m_userGestureToken && protect(m_userGestureToken)->hasExpired(UserGestureToken::maximumIntervalForUserGestureForwardingForFetch()))
        m_userGestureToken = nullptr;

    if (readyState() != DONE || !m_userGestureToken || !m_userGestureToken->processingUserGesture()) {
        EventTarget::dispatchEvent(event);
        return;
    }

    UserGestureIndicator gestureIndicator(m_userGestureToken, UserGestureToken::GestureScope::MediaOnly);
    EventTarget::dispatchEvent(event);
}

void XMLHttpRequest::dispatchErrorEvents(const AtomString& type)
{
    if (!m_uploadComplete) {
        m_uploadComplete = true;
        RefPtr upload = [&] {
            Locker locker { m_gcLock };
            return m_upload.get();
        }();
        if (upload && m_uploadListenerFlag) {
            upload->dispatchProgressEvent(type, 0, 0);
            upload->dispatchProgressEvent(eventNames().loadendEvent, 0, 0);
        }
    }
    m_progressEventThrottle->dispatchErrorProgressEvent(type);
    m_progressEventThrottle->dispatchErrorProgressEvent(eventNames().loadendEvent);
}

void XMLHttpRequest::timeoutTimerFired()
{
    if (!m_loadingActivity)
        return;
    protect(m_loadingActivity->loader)->computeIsDone();
}

void XMLHttpRequest::notifyIsDone(bool isDone)
{
    if (isDone)
        return;
    didReachTimeout();
}

void XMLHttpRequest::didReachTimeout()
{
    Ref<XMLHttpRequest> protectedThis(*this);
    if (!internalAbort())
        return;

    clearResponse();
    clearRequest();

    m_sendFlag = false;
    m_error = true;
    m_exceptionCode = ExceptionCode::TimeoutError;

    if (!m_async) {
        m_readyState = DONE;
        return;
    }

    changeState(DONE);

    dispatchErrorEvents(eventNames().timeoutEvent);
}

void XMLHttpRequest::suspend(ReasonForSuspension)
{
    m_progressEventThrottle->suspend();
}

void XMLHttpRequest::resume()
{
    m_progressEventThrottle->resume();
}

void XMLHttpRequest::stop()
{
    internalAbort();
}

void XMLHttpRequest::contextDestroyed()
{
    ASSERT(!m_loadingActivity);
    ActiveDOMObject::contextDestroyed();
}

void XMLHttpRequest::updateHasRelevantEventListener()
{
    bool uploadHasRelevantEventListener = [&] {
        Locker locker { m_gcLock };
        return m_upload && m_upload->hasRelevantEventListener();
    }();
    m_hasRelevantEventListener = hasEventListeners(eventNames().abortEvent)
        || hasEventListeners(eventNames().errorEvent)
        || hasEventListeners(eventNames().loadEvent)
        || hasEventListeners(eventNames().loadendEvent)
        || hasEventListeners(eventNames().progressEvent)
        || hasEventListeners(eventNames().readystatechangeEvent)
        || hasEventListeners(eventNames().timeoutEvent)
        || uploadHasRelevantEventListener;
}

void XMLHttpRequest::eventListenersDidChange()
{
    updateHasRelevantEventListener();
}

// An XMLHttpRequest object must not be garbage collected if its state is either opened with the send() flag set, headers received, or loading, and
// it has one or more event listeners registered whose type is one of readystatechange, progress, abort, error, load, timeout, and loadend.
bool XMLHttpRequest::virtualHasPendingActivity() const
{
    if (!m_hasRelevantEventListener)
        return false;

    switch (readyState()) {
    case OPENED:
        return m_sendFlag;
    case HEADERS_RECEIVED:
    case LOADING:
        return true;
    case UNSENT:
    case DONE:
        break;
    }
    return false;
}

void XMLHttpRequest::dispatchThrottledProgressEventIfNeeded()
{
    m_progressEventThrottle->dispatchThrottledProgressEventIfNeeded();
}

template<typename Visitor>
void XMLHttpRequest::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    Locker locker { m_gcLock };
    if (m_upload)
        addWebCoreOpaqueRoot(visitor, *m_upload);

    m_responseDocumentWrapper.visitInGCThread(visitor);
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(XMLHttpRequest);

} // namespace WebCore
