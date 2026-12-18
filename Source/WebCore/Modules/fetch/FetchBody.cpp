/*
 * Copyright (C) 2016 Canon Inc.
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted, provided that the following conditions
 * are required to be met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Canon Inc. nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY CANON INC. AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL CANON INC. AND ITS CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "FetchBody.h"

#include "ContextDestructionObserverInlines.h"
#include "Document.h"
#include "FetchBodyOwner.h"
#include "FetchBodySource.h"
#include "FetchHeaders.h"
#include "HTTPHeaderValues.h"
#include "HTTPParsers.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMConvertStrings.h"
#include "JSDOMFormData.h"
#include "JSDOMPromiseDeferred.h"
#include "MIMEType.h"
#include "PendingStreamState.h"
#include "ReadableStreamSource.h"
#include "ReadableStreamToSharedBufferSink.h"
#include "SharedBuffer.h"
#include "StreamPipeOptions.h"
#include "TransformStream.h"
#include "WritableStream.h"
#include <JavaScriptCore/ArrayBufferView.h>
#include <wtf/Borrow.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

FetchBody::~FetchBody() = default;

ExceptionOr<FetchBody> FetchBody::extract(Init&& value, String& contentType)
{
    return WTF::switchOn(WTF::move(value),
        [&](Ref<Blob>&& blobMoveIn) -> ExceptionOr<FetchBody> {
            Ref blob = WTF::move(blobMoveIn);
            if (!blob->type().isEmpty())
                contentType = blob->type();
            return FetchBody(WTF::move(blob));
        },
        [&](Ref<DOMFormData>&& domFormDataMoveIn) -> ExceptionOr<FetchBody> {
            Ref domFormData = WTF::move(domFormDataMoveIn);
            auto formData = FormData::createMultiPart(domFormData.get());
            contentType = makeString("multipart/form-data; boundary="_s, formData->boundary());
            return FetchBody(WTF::move(formData), WTF::move(domFormData));
        },
        [&](Ref<URLSearchParams>&& params) -> ExceptionOr<FetchBody> {
            contentType = HTTPHeaderValues::formURLEncodedContentType();
            return FetchBody(WTF::move(params));
        },
        [&](Ref<ArrayBuffer>&& buffer) -> ExceptionOr<FetchBody> {
            return FetchBody(WTF::move(buffer));
        },
        [&](Ref<ArrayBufferView>&& buffer) -> ExceptionOr<FetchBody> {
            return FetchBody(WTF::move(buffer));
        },
        [&](Ref<ReadableStream>&& streamMoveIn) -> ExceptionOr<FetchBody> {
            Ref stream = WTF::move(streamMoveIn);
            if (stream->isDisturbed())
                return Exception { ExceptionCode::TypeError, "Input body is disturbed."_s };
            if (stream->isLocked())
                return Exception { ExceptionCode::TypeError, "Input body is locked."_s };

            return FetchBody(WTF::move(stream));
        },
        [&](String&& value) -> ExceptionOr<FetchBody> {
            contentType = HTTPHeaderValues::textPlainContentType();
            return FetchBody(WTF::move(value));
        }
    );
}

std::optional<FetchBody> FetchBody::fromFormData(ScriptExecutionContext& context, Ref<FormData>&& formDataMoveIn)
{
    Ref formData = WTF::move(formDataMoveIn);
    ASSERT(!formData->isEmpty());

    if (auto buffer = formData->asSharedBuffer()) {
        FetchBody body;
        protect(body.consumer())->setData(buffer.releaseNonNull());
        return body;
    }

    auto url = formData->asBlobURL();
    if (!url.isNull()) {
        // FIXME: Properly set mime type and size of the blob.
        Ref<Blob> blob = Blob::deserialize(&context, url, { }, { }, 0, { });
        return FetchBody { WTF::move(blob) };
    }

    return FetchBody { WTF::move(formData) };
}

void FetchBody::arrayBuffer(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    consumer().setType(FetchBodyConsumer::Type::ArrayBuffer);
    consume(owner, WTF::move(promise));
}

void FetchBody::blob(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    consumer().setType(FetchBodyConsumer::Type::Blob);
    consume(owner, WTF::move(promise));
}

void FetchBody::bytes(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    consumer().setType(FetchBodyConsumer::Type::Bytes);
    consume(owner, WTF::move(promise));
}

void FetchBody::json(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    if (isText()) {
        fulfillPromiseWithJSON(WTF::move(promise), textBody());
        return;
    }
    consumer().setType(FetchBodyConsumer::Type::JSON);
    consume(owner, WTF::move(promise));
}

void FetchBody::text(FetchBodyOwner& owner, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    if (isText()) {
        promise->resolve<IDLDOMString>(textBody());
        return;
    }
    consumer().setType(FetchBodyConsumer::Type::Text);
    consume(owner, WTF::move(promise));
}

void FetchBody::formData(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    consumer().setType(FetchBodyConsumer::Type::FormData);
    consume(owner, WTF::move(promise));
}

void FetchBody::consumeOnceLoadingFinished(FetchBodyConsumer::Type type, Ref<DeferredPromise>&& promise)
{
    CheckedRef consumer = this->consumer();
    consumer->setType(type);
    consumer->setConsumePromise(WTF::move(promise));
}

void FetchBody::consume(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    if (isArrayBuffer()) {
        consumeArrayBuffer(owner, WTF::move(promise));
        return;
    }
    if (isArrayBufferView()) {
        consumeArrayBufferView(owner, WTF::move(promise));
        return;
    }
    if (isText()) {
        consumeText(owner, WTF::move(promise), textBody());
        return;
    }
    if (isURLSearchParams()) {
        consumeText(owner, WTF::move(promise), protect(urlSearchParamsBody())->toString());
        return;
    }
    if (isBlob()) {
        consumeBlob(owner, WTF::move(promise));
        return;
    }
    if (isFormData()) {
        consumeFormData(owner, WTF::move(promise));
        return;
    }

    protect(consumer())->resolve(WTF::move(promise), owner.mimeType(), &owner, protect(m_readableStream).get());
}

void FetchBody::consumeAsStream(FetchBodyOwner& owner, FetchBodySource& source)
{
    bool closeStream = false;
    if (isArrayBuffer())
        closeStream = source.enqueue(ArrayBuffer::tryCreate(protect(arrayBufferBody())->span()));
    else if (isArrayBufferView())
        closeStream = source.enqueue(ArrayBuffer::tryCreate(protect(arrayBufferViewBody())->span()));
    else if (isText()) {
        auto data = utf8Bytes(textBody());
        closeStream = source.enqueue(ArrayBuffer::tryCreate(borrow(data)->span()));
    } else if (isURLSearchParams()) {
        auto data = utf8Bytes(protect(urlSearchParamsBody())->toString());
        closeStream = source.enqueue(ArrayBuffer::tryCreate(borrow(data)->span()));
    } else if (isBlob())
        owner.loadBlob(protect(blobBody()).get(), nullptr);
    else if (isFormData())
        protect(consumer())->consumeFormDataAsStream(protect(formDataBody()).get(), source, protect(owner.scriptExecutionContext()).get());
    else if (CheckedRef consumer = this->consumer(); consumer->hasData())
        closeStream = source.enqueue(consumer->asArrayBuffer());
    else
        closeStream = true;

    if (closeStream)
        source.close();
}

void FetchBody::consumeArrayBuffer(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    protect(consumer())->resolveWithData(WTF::move(promise), owner.mimeType(), protect(arrayBufferBody())->span());
    m_data = nullptr;
}

void FetchBody::consumeArrayBufferView(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    protect(consumer())->resolveWithData(WTF::move(promise), owner.mimeType(), protect(arrayBufferViewBody())->span());
    m_data = nullptr;
}

void FetchBody::consumeText(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise, const String& text)
{
    auto data = utf8Bytes(text);
    protect(consumer())->resolveWithData(WTF::move(promise), owner.mimeType(), borrow(data)->span());
    m_data = nullptr;
}

void FetchBody::consumeBlob(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    CheckedPtr consumer = m_consumer.get();
    RELEASE_ASSERT(consumer);
    consumer->setConsumePromise(WTF::move(promise));
    owner.loadBlob(protect(blobBody()).get(), consumer.get());
    m_data = nullptr;
}

void FetchBody::consumeFormData(FetchBodyOwner& owner, Ref<DeferredPromise>&& promise)
{
    protect(consumer())->resolveWithFormData(WTF::move(promise), owner.mimeType(), protect(formDataBody()).get(), protect(owner.scriptExecutionContext()).get());
    m_data = nullptr;
}

void FetchBody::loadingFailed(const Exception& exception)
{
    protect(consumer())->loadingFailed(exception);
}

void FetchBody::loadingSucceeded(const std::optional<MIMEType>& mimeType)
{
    protect(consumer())->loadingSucceeded(mimeType);
}

RefPtr<FormData> FetchBody::bodyAsFormData() const
{
    if (isText())
        return FormData::create(utf8Bytes(textBody()));
    if (isURLSearchParams())
        return FormData::create(utf8Bytes(protect(urlSearchParamsBody())->toString()));
    if (isBlob()) {
        auto body = FormData::create();
        body->appendBlob(blobBody().url());
        return body;
    }
    if (isArrayBuffer())
        return FormData::create(protect(arrayBufferBody())->span());
    if (isArrayBufferView())
        return FormData::create(protect(arrayBufferViewBody())->span());
    if (isFormData())
        return &const_cast<FormData&>(formDataBody());
    if (RefPtr data = protect(const_cast<FetchBody*>(this)->consumer())->data())
        return FormData::create(data->makeContiguous()->span());
    if (isReadableStream()) {
        ASSERT(m_pendingStreamState);
        Ref formData = FormData::create(PendingStreamIdentifier::generate(), protect(m_pendingStreamState));
        return formData;
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

Ref<ReadableStreamToSharedBufferSink> FetchBody::startPendingStreamUpload(ScriptExecutionContext& context)
{
    ASSERT(isReadableStream());
    ASSERT(!m_pendingStreamState);

    Ref state = PendingStreamState::create();
    m_pendingStreamState = state.copyRef();

    static constexpr size_t desiredBufferingSize = 64 * 1024;
    Ref sink = ReadableStreamToSharedBufferSink::create([state](auto&& result) mutable {
        WTF::switchOn(result,
            [&](std::nullptr_t) { state->endStream(); },
            [&](std::span<const uint8_t> chunk) { state->appendData(SharedBuffer::create(chunk)); },
            [&](JSC::JSValue) { state->errorStream(-1); },
            [&](Exception&) { state->errorStream(-1); }
        );
    }, desiredBufferingSize);

    state->setQueueDrainedHandler([weakSink = WeakPtr { sink.get() }, identifier = context.identifier()] {
        ScriptExecutionContext::postTaskTo(identifier, [weakSink](auto&) {
            if (RefPtr sink = weakSink)
                sink->resumeReading();
        });
    });
    state->setCancelCallback([weakSink = WeakPtr { sink }, contextIdentifier = context.identifier()] {
        ScriptExecutionContext::postTaskTo(contextIdentifier, [weakSink](auto& context) {
            auto* globalObject = downcast<JSDOMGlobalObject>(context.globalObject());
            if (!globalObject)
                return;

            if (RefPtr sink = weakSink) {
                JSC::JSLockHolder lock(globalObject->vm());
                // FIXME: Provide a meaningful reason.
                sink->cancel(*globalObject, JSC::jsUndefined());
            }
        });
    });

    sink->pipeFrom(protect(readableStreamBody()));
    return sink;
}

void FetchBody::cancelReadableStream()
{
    if (m_consumer)
        protect(m_consumer)->cancelReadableStream();
}

void FetchBody::convertReadableStreamToArrayBuffer(FetchBodyOwner& owner, CompletionHandler<void(std::optional<Exception>&&)>&& completionHandler)
{
    ASSERT(hasReadableStream());

    protect(consumer())->extract(*protect(readableStream()), [owner = Ref { owner }, data = SharedBufferBuilder(), completionHandler = WTF::move(completionHandler)](auto&& result) mutable {
        WTF::switchOn(WTF::move(result),
            [&](std::nullptr_t) {
                if (RefPtr arrayBuffer = data.takeBufferAsArrayBuffer())
                    owner->body().m_data = *arrayBuffer;
                completionHandler({ });
            },
            [&](std::span<const uint8_t>&& chunk) {
                data.append(chunk);
            },
            [&](JSC::JSValue) {
                completionHandler(Exception { ExceptionCode::TypeError, "Load failed"_s });
            },
            [&](Exception&& error) {
                completionHandler(WTF::move(error));
            }
        );
    });
}

FetchBody::TakenData FetchBody::take()
{
    if (m_consumer && m_consumer->hasData()) {
        auto buffer = protect(consumer())->takeData();
        if (!buffer)
            return nullptr;
        return buffer->makeContiguous();
    }

    if (isBlob()) {
        auto body = FormData::create();
        body->appendBlob(blobBody().url());
        return TakenData { WTF::move(body) };
    }

    if (isFormData())
        return formDataBody();

    if (isText())
        return SharedBuffer::create(utf8Bytes(textBody()));
    if (isURLSearchParams())
        return SharedBuffer::create(utf8Bytes(protect(urlSearchParamsBody())->toString()));

    if (isArrayBuffer())
        return SharedBuffer::create(protect(arrayBufferBody())->span());
    if (isArrayBufferView())
        return SharedBuffer::create(protect(arrayBufferViewBody())->span());

    return nullptr;
}

FetchBodyConsumer& FetchBody::consumer()
{
    if (!m_consumer)
        m_consumer = makeUnique<FetchBodyConsumer>(FetchBodyConsumer::Type::None);
    return *m_consumer;
}

FetchBody FetchBody::clone(JSDOMGlobalObject& globalObject)
{
    ASSERT(!isFormData() || !protect(formDataBody())->isPendingStream());

    FetchBody clone(protect(consumer())->clone(), RefPtr { m_formDataSource });

    if (isArrayBuffer())
        clone.m_data = protect(arrayBufferBody());
    else if (isArrayBufferView())
        clone.m_data = protect(arrayBufferViewBody());
    else if (isBlob())
        clone.m_data = protect(blobBody());
    else if (isFormData())
        clone.m_data = protect(formDataBody());
    else if (isText())
        clone.m_data = textBody();
    else if (isURLSearchParams())
        clone.m_data = protect(urlSearchParamsBody());
    else if (RefPtr readableStream = m_readableStream) {
        auto clones = readableStream->tee(globalObject, true);
        ASSERT(!clones.hasException());
        if (!clones.hasException()) {
            auto pair = clones.releaseReturnValue();
            m_data = borrow(pair)[0];
            m_readableStream = WTF::move(borrow(pair)[0]);
            clone.m_data = borrow(pair)[1];
            clone.m_readableStream = WTF::move(borrow(pair)[1]);
        }
    }
    return clone;
}

FetchBody FetchBody::createProxy(JSDOMGlobalObject& globalObject)
{
    FetchBody proxy;

    proxy.m_consumer = std::exchange(m_consumer, { });
    proxy.m_data = std::exchange(m_data, { });
    proxy.m_formDataSource = std::exchange(m_formDataSource, { });

    if (!proxy.isReadableStream())
        return proxy;

    auto identityTransformOrException = TransformStream::create(globalObject, { }, { }, { });
    ASSERT(!identityTransformOrException.hasException());
    if (identityTransformOrException.hasException())
        return proxy;

    Ref identityTransform = identityTransformOrException.releaseReturnValue();
    auto proxyStreamOrException = Ref { *m_readableStream }->pipeThrough(globalObject, { identityTransform->readable(), identityTransform->writable() }, { });
    ASSERT(!proxyStreamOrException.hasException());
    if (proxyStreamOrException.hasException())
        return proxy;

    Ref proxyStream = proxyStreamOrException.releaseReturnValue();
    proxy.m_data = proxyStream.get();
    proxy.m_readableStream = WTF::move(proxyStream);

    return proxy;
}

}
