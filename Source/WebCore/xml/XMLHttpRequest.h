/*
 *  Copyright (C) 2003, 2006, 2008 Apple Inc. All rights reserved.
 *  Copyright (C) 2005, 2006 Alexey Proskuryakov <ap@nypop.com>
 *  Copyright (C) 2011 Google Inc. All rights reserved.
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

#pragma once

#include "ActiveDOMObject.h"
#include "EventTargetInterfaces.h"
#include "FormData.h"
#include "ResourceResponse.h"
#include "SharedBuffer.h"
#include "ThreadableLoaderClient.h"
#include "Timer.h"
#include "URLKeepingBlobAlive.h"
#include "UserGestureIndicator.h"
#include <wtf/URL.h>
#include "XMLHttpRequestEventTarget.h"
#include <WebCore/JSValueInWrappedObject.h>
#include <wtf/CancellableTask.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/StringBuilder.h>

namespace JSC {
class ArrayBuffer;
class ArrayBufferView;
class JSCell;
class JSGlobalObject;
class JSValue;
}

namespace WebCore {

class Blob;
class Document;
class DOMFormData;
class SecurityOrigin;
class TextResourceDecoder;
class ThreadableLoader;
class URLSearchParams;
class WeakPtrImplWithEventTargetData;
class XMLHttpRequestProgressEventThrottle;
class XMLHttpRequestUpload;
enum class ExceptionCode : uint8_t;
struct OwnedString;
template<typename> class ExceptionOr;

class XMLHttpRequest final : public ActiveDOMObject, public RefCounted<XMLHttpRequest>, private ThreadableLoaderClient, public XMLHttpRequestEventTarget {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(XMLHttpRequest, WEBCORE_EXPORT);
public:
    static Ref<XMLHttpRequest> create(ScriptExecutionContext&);
    WEBCORE_EXPORT ~XMLHttpRequest();

    // ActiveDOMObject, ThreadableLoaderClient.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    USING_CAN_MAKE_WEAKPTR(EventTarget);

    // Keep it in 3bits.
    enum State : uint8_t {
        UNSENT = 0,
        OPENED = 1,
        HEADERS_RECEIVED = 2,
        LOADING = 3,
        DONE = 4
    };

    void didReachTimeout();

    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::XMLHttpRequest; }
    ScriptExecutionContext* scriptExecutionContext() const final;

    using SendTypes = Variant<Ref<Document>, Ref<Blob>, Ref<JSC::ArrayBufferView>, Ref<JSC::ArrayBuffer>, Ref<DOMFormData>, String, Ref<URLSearchParams>>;

    const URL& url() const LIFETIME_BOUND { return m_url; }
    String statusText() const;
    int status() const;
    State readyState() const { return m_readyState; }
    bool withCredentials() const { return m_includeCredentials; }
    ExceptionOr<void> setWithCredentials(bool);
    ExceptionOr<void> open(const String& method, const String& url);
    ExceptionOr<void> open(const String& method, const URL&, bool async);
    ExceptionOr<void> open(const String& method, const String&, bool async, const String& user, const String& password);
    ExceptionOr<void> send(std::optional<SendTypes>&&);
    void abort();
    ExceptionOr<void> setRequestHeader(const String& name, const String& value);
    ExceptionOr<void> overrideMimeType(const String& override);
    bool doneWithoutErrors() const { return !m_error && readyState() == DONE; }
    String getAllResponseHeaders() const;
    String getResponseHeader(const String& name) const;
    ExceptionOr<OwnedString> responseText();
    String responseTextIgnoringResponseType() const { return m_responseBuilder.toStringPreserveCapacity(); }
    enum class FinalMIMEType : bool { No, Yes };
    String responseMIMEType(FinalMIMEType = FinalMIMEType::No) const;

    // Bindings only: the caller wraps the result and passes the wrapper to keepResponseDocumentAlive().
    ExceptionOr<RefPtr<Document>> responseXML();
    // The JS wrappers of this request keep the response document's wrapper (and so the document)
    // alive by visiting it; this object holds the document only weakly (GC DOM Phase 2). `owner` is
    // the calling wrapper (for the write barrier).
    void keepResponseDocumentAlive(JSC::JSGlobalObject&, const JSC::JSCell& owner, JSC::JSValue documentWrapper);

    Ref<Blob> createResponseBlob();
    RefPtr<JSC::ArrayBuffer> createResponseArrayBuffer();

    unsigned timeout() const { return m_timeoutMilliseconds; }
    ExceptionOr<void> setTimeout(unsigned);

    bool responseCacheIsValid() const { return m_responseCacheIsValid; }
    void didCacheResponse();

    // Keep it in 3bits.
    enum class ResponseType : uint8_t {
        EmptyString = 0,
        Arraybuffer = 1,
        Blob = 2,
        Document = 3,
        Json = 4,
        Text = 5,
    };
    ExceptionOr<void> setResponseType(ResponseType);
    ResponseType responseType() const { return m_responseType; }

    String responseURL() const;

    XMLHttpRequestUpload& upload();

    const ResourceResponse& resourceResponse() const LIFETIME_BOUND { return m_response; }

    NODELETE size_t memoryCost() const;

    using EventTarget::dispatchEvent;
    void dispatchEvent(Event&) override;

    void dispatchThrottledProgressEventIfNeeded();

    template<typename Visitor> void visitAdditionalChildrenInGCThread(Visitor&);

private:
    friend class XMLHttpRequestUpload;
    explicit XMLHttpRequest(ScriptExecutionContext&);

    void updateHasRelevantEventListener();
    void handleCancellation();

    // EventTarget.
    void eventListenersDidChange() final;

    PAL::TextEncoding finalResponseCharset() const;

    // ActiveDOMObject
    void contextDestroyed() override;
    void suspend(ReasonForSuspension) override;
    void resume() override;
    void stop() override;
    bool virtualHasPendingActivity() const final;

    void refEventTarget() override { ref(); }
    void derefEventTarget() override { deref(); }

    Document* document() const;
    SecurityOrigin* securityOrigin() const;

    // ThreadableLoaderClient
    void didSendData(unsigned long long bytesSent, unsigned long long totalBytesToBeSent) override;
    void didReceiveResponse(ScriptExecutionContextIdentifier, std::optional<ResourceLoaderIdentifier>, const ResourceResponse&) override;
    void didReceiveData(const SharedBuffer&) override;
    void didFinishLoading(ScriptExecutionContextIdentifier, std::optional<ResourceLoaderIdentifier>, const NetworkLoadMetrics&) override;
    void didFail(std::optional<ScriptExecutionContextIdentifier>, const ResourceError&) override;
    void notifyIsDone(bool) final;

    std::optional<ExceptionOr<void>> prepareToSend();
    ExceptionOr<void> send(Ref<URLSearchParams>&&);
    ExceptionOr<void> send(Ref<Document>&&);
    ExceptionOr<void> send(String&& = { });
    ExceptionOr<void> send(Ref<Blob>&&);
    ExceptionOr<void> send(Ref<DOMFormData>&&);
    ExceptionOr<void> send(Ref<JSC::ArrayBuffer>&&);
    ExceptionOr<void> send(Ref<JSC::ArrayBufferView>&&);
    ExceptionOr<void> sendStringData(String&&, const String& defaultContentType);
    ExceptionOr<void> sendBytesData(std::span<const uint8_t>);

    void changeState(State);
    void callReadyStateChangeListener();

    // Returns false when cancelling the loader within internalAbort() triggers an event whose callback starts a new request.
    // In that case, the function calling internalAbort should exit.
    bool internalAbort();

    void clearResponse();
    void clearResponseBuffers();
    void clearRequest();

    ExceptionOr<void> createRequest();

    void timeoutTimerFired();

    void genericError();
    void networkError();
    void queueNetworkError();
    void abortError();

    void dispatchErrorEvents(const AtomString&);

    Ref<TextResourceDecoder> createDecoder() const;

    bool m_async : 1 { true };
    bool m_includeCredentials : 1 { false };
    bool m_sendFlag : 1 { false };
    bool m_createdDocument : 1 { false };
    bool m_hasResponseDocument : 1 { false }; // m_createdDocument, and the document was not null.
    bool m_error : 1 { false };
    bool m_uploadListenerFlag : 1 { false };
    bool m_uploadComplete : 1 { false };
    bool m_responseCacheIsValid : 1 { false };
    State m_readyState : 3 { UNSENT };
    ResponseType m_responseType : 3 { ResponseType::EmptyString };

    unsigned m_timeoutMilliseconds { 0 };

    Lock m_gcLock;
    const std::unique_ptr<XMLHttpRequestUpload> m_upload WTF_GUARDED_BY_LOCK(m_gcLock);

    URLKeepingBlobAlive m_url;
    String m_method;
    HTTPHeaderMap m_requestHeaders;
    RefPtr<FormData> m_requestEntityBody;
    String m_mimeTypeOverride;

    struct LoadingActivity {
        Ref<XMLHttpRequest> protectedThis; // Keep object alive while loading even if there is no longer a JS wrapper.
        Ref<ThreadableLoader> loader;
    };
    std::optional<LoadingActivity> m_loadingActivity;

    ResourceResponse m_response;

    RefPtr<TextResourceDecoder> m_decoder;

    // GC DOM Phase 2 (must-convert #36): the response document is not owned by this refcounted
    // object, whose lifetime JS controls (an owning reference would become a pin on the document
    // once nodes are GC allocated). It is kept alive by m_responseDocumentWrapper, which every JS
    // wrapper of this request visits (visitAdditionalChildrenInGCThread()), as the document's opaque
    // root used to be. Both are main-thread only; the GC thread only visits the JS value.
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_responseDocument;
    JSValueInWrappedObject m_responseDocumentWrapper;

    SharedBufferBuilder m_binaryResponseBuilder;

    StringBuilder m_responseBuilder;

    // Used for progress event tracking.
    long long m_receivedLength { 0 };

    const UniqueRef<XMLHttpRequestProgressEventThrottle> m_progressEventThrottle;

    mutable String m_allResponseHeaders;

    Timer m_timeoutTimer;

    MonotonicTime m_sendingTime;

    std::optional<ExceptionCode> m_exceptionCode;
    RefPtr<UserGestureToken> m_userGestureToken;
    bool m_hasRelevantEventListener { false };
    TaskCancellationGroup m_errorTaskCancellationGroup;
    bool m_wasDidSendDataCalledForTotalBytes { false };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENTTARGET(XMLHttpRequest)
