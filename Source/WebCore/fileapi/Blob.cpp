/*
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) 2012-2024 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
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
#include "Blob.h"

#include "BlobBuilder.h"
#include "BlobLoader.h"
#include "BlobPart.h"
#include "BlobURL.h"
#include "ContextDestructionObserverInlines.h"
#include "File.h"
#include "JSDOMConvertBufferSource.h"
#include "JSDOMConvertStrings.h"
#include "JSDOMPromise.h"
#include "JSDOMPromiseDeferred.h"
#include "PolicyContainer.h"
#include "ReadableStream.h"
#include "ScriptExecutionContext.h"
#include "ScriptWrappableInlines.h"
#include "SecurityOrigin.h"
#include "SharedBuffer.h"
#include "ThreadableBlobRegistry.h"
#include "WebCoreOpaqueRoot.h"
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/Uint8Array.h>
#include <wtf/Borrow.h>
#include <wtf/Lock.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/text/CString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BlobLoader);
WTF_MAKE_TZONE_ALLOCATED_IMPL(Blob);

class BlobURLRegistry final : public URLRegistry {
public:
    void registerURL(const ScriptExecutionContext&, const URL&, URLRegistrable&) final;
    void unregisterURL(const URL&, const SecurityOriginData&) final;
    void unregisterURLsForContext(const ScriptExecutionContext&) final;

    static URLRegistry& registry();

    Lock m_urlsPerContextLock;
    HashMap<ScriptExecutionContextIdentifier, HashSet<URL>> m_urlsPerContext WTF_GUARDED_BY_LOCK(m_urlsPerContextLock);
};

void BlobURLRegistry::registerURL(const ScriptExecutionContext& context, const URL& publicURL, URLRegistrable& blob)
{
    ASSERT(&blob.registry() == this);
    {
        Locker locker { m_urlsPerContextLock };
        m_urlsPerContext.add(context.identifier(), HashSet<URL>()).iterator->value.add(publicURL.isolatedCopy());
    }
    ThreadableBlobRegistry::registerBlobURL(protect(context.securityOrigin()).get(), context.policyContainer(), publicURL, downcast<Blob>(blob).url(), context.topOrigin().data());
}

void BlobURLRegistry::unregisterURL(const URL& url, const SecurityOriginData& topOrigin)
{
    bool isURLRegistered = false;
    {
        Locker locker { m_urlsPerContextLock };
        std::optional<ScriptExecutionContextIdentifier> contextToRemove;
        for (auto& [contextIdentifier, urls] : borrow(m_urlsPerContext)) {
            if (!urls.remove(url))
                continue;
            if (urls.isEmpty())
                contextToRemove = contextIdentifier;
            isURLRegistered = true;
            break;
        }
        if (contextToRemove)
            m_urlsPerContext.remove(*contextToRemove);
    }
    if (!isURLRegistered)
        return;

    ThreadableBlobRegistry::unregisterBlobURL(url, topOrigin);
}

void BlobURLRegistry::unregisterURLsForContext(const ScriptExecutionContext& context)
{
    HashSet<URL> urlsForContext;
    {
        Locker locker { m_urlsPerContextLock };
        urlsForContext = m_urlsPerContext.take(context.identifier());
    }
    for (auto& url : urlsForContext)
        ThreadableBlobRegistry::unregisterBlobURL(url, context.topOrigin().data());
}

URLRegistry& BlobURLRegistry::registry()
{
    static NeverDestroyed<BlobURLRegistry> instance;
    return instance;
}

Blob::Blob(UninitializedContructor, ScriptExecutionContext* context, URL&& url, String&& type)
    : ActiveDOMObject(context)
    , m_type(WTF::move(type))
    , m_internalURL(WTF::move(url))
{
}

Blob::Blob(ScriptExecutionContext* context)
    : ActiveDOMObject(context)
    , m_size(0)
    , m_internalURL(BlobURL::createInternalURL())
{
    ThreadableBlobRegistry::registerInternalBlobURL(m_internalURL, { }, { });
}

size_t Blob::memoryCostForParts(const std::optional<Vector<BlobPartVariant>>& blobPartVariants)
{
    size_t memoryCost = 0;
    if (blobPartVariants) {
        for (auto& blobPartVariant : borrow(*blobPartVariants)) {
            WTF::switchOn(blobPartVariant,
                [&](const Ref<Blob>& blob) {
                    memoryCost += blob->memoryCost();
                },
                [&](const Ref<JSC::ArrayBufferView>& view) {
                    memoryCost += view->byteLength();
                },
                [&](const Ref<JSC::ArrayBuffer>& array) {
                    memoryCost += array->byteLength();
                },
                [&](const String& string) {
                    memoryCost += string.sizeInBytes();
                }
            );
        }
    }
    return memoryCost;
}

static std::optional<Vector<BlobPart>> buildBlobData(std::optional<Vector<BlobPartVariant>>&& blobPartVariants, const BlobPropertyBag& propertyBag)
{
    BlobBuilder builder(propertyBag.endings);
    if (blobPartVariants) {
        for (auto& blobPartVariant : borrow(*blobPartVariants)) {
            bool success = true;
            WTF::switchOn(WTF::move(blobPartVariant),
                [&](Ref<Blob>&& part) {
                    builder.append(WTF::move(part));
                },
                [&](auto&& part) {
                    success = builder.append(WTF::move(part));
                }
            );
            // A blob part can be larger than the buffer we are able to allocate for it.
            if (!success)
                return std::nullopt;
        }
    }
    return builder.finalize();
}

ExceptionOr<Vector<BlobPart>> Blob::blobDataForParts(std::optional<Vector<BlobPartVariant>>&& blobPartVariants, const BlobPropertyBag& propertyBag)
{
    auto blobData = buildBlobData(WTF::move(blobPartVariants), propertyBag);
    if (!blobData)
        return Exception { ExceptionCode::RangeError, "Blob parts are too large"_s };
    return WTF::move(*blobData);
}

ExceptionOr<Ref<Blob>> Blob::create(ScriptExecutionContext& context, std::optional<Vector<BlobPartVariant>>&& blobPartVariants, const BlobPropertyBag& propertyBag)
{
    auto memoryCost = memoryCostForParts(blobPartVariants);
    auto blobData = blobDataForParts(WTF::move(blobPartVariants), propertyBag);
    if (blobData.hasException())
        return blobData.releaseException();

    Ref blob = adoptRef(*new Blob(context, blobData.releaseReturnValue(), memoryCost, propertyBag));
    blob->suspendIfNeeded();
    return blob;
}

Blob::Blob(ScriptExecutionContext& context, Vector<BlobPart>&& blobData, size_t memoryCost, const BlobPropertyBag& propertyBag)
    : ActiveDOMObject(&context)
    , m_type(normalizedContentType(propertyBag.type))
    , m_memoryCost(memoryCost)
    , m_internalURL(BlobURL::createInternalURL())
{
    ThreadableBlobRegistry::registerInternalBlobURL(m_internalURL, WTF::move(blobData), m_type);
}

Blob::Blob(ScriptExecutionContext* context, Vector<uint8_t>&& data, const String& contentType)
    : ActiveDOMObject(context)
    , m_type(contentType)
    , m_size(data.size())
    , m_memoryCost(data.size())
    , m_internalURL(BlobURL::createInternalURL())
{
    ThreadableBlobRegistry::registerInternalBlobURL(m_internalURL, { BlobPart(WTF::move(data)) }, contentType);
}

Blob::Blob(ScriptExecutionContext* context, Ref<FragmentedSharedBuffer>&& buffer, const String& contentType)
    : ActiveDOMObject(context)
    , m_type(contentType)
    , m_size(buffer->size())
    , m_memoryCost(buffer->size())
    , m_internalURL(BlobURL::createInternalURL())
{
    BlobBuilder builder(EndingType::Transparent);
    builder.append(WTF::move(buffer));
    ThreadableBlobRegistry::registerInternalBlobURL(m_internalURL, builder.finalize(), contentType);
}

Blob::Blob(ReferencingExistingBlobConstructor, ScriptExecutionContext* context, const Blob& blob)
    : ActiveDOMObject(context)
    , m_type(blob.type())
    , m_size(blob.size())
    , m_memoryCost(blob.memoryCost())
    , m_internalURL(BlobURL::createInternalURL())
{
    ThreadableBlobRegistry::registerInternalBlobURL(m_internalURL, { BlobPart(blob.url()) } , m_type);
}

Blob::Blob(DeserializationContructor, ScriptExecutionContext* context, const URL& srcURL, const String& type, std::optional<unsigned long long> size, unsigned long long memoryCost, const String& fileBackedPath)
    : ActiveDOMObject(context)
    , m_type(normalizedContentType(type))
    , m_size(size)
    , m_memoryCost(memoryCost)
    , m_internalURL(BlobURL::createInternalURL())
{
    if (fileBackedPath.isEmpty())
        ThreadableBlobRegistry::registerBlobURL(nullptr, { }, m_internalURL, srcURL, std::nullopt);
    else
        ThreadableBlobRegistry::registerInternalBlobURLOptionallyFileBacked(m_internalURL, srcURL, fileBackedPath, m_type);
}

Blob::Blob(ScriptExecutionContext* context, const URL& srcURL, long long start, long long end, unsigned long long memoryCost, const String& type)
    : ActiveDOMObject(context)
    , m_type(normalizedContentType(type))
    , m_memoryCost(memoryCost)
    , m_internalURL(BlobURL::createInternalURL())
    // m_size is not necessarily equal to end - start so we do not initialize it here.
{
    ThreadableBlobRegistry::registerInternalBlobURLForSlice(m_internalURL, srcURL, start, end, m_type);
}

Blob::~Blob()
{
    ThreadableBlobRegistry::unregisterBlobURL(m_internalURL, std::nullopt);
    while (!m_blobLoaders.isEmpty())
        protect(*m_blobLoaders.begin())->cancel();
}

Ref<Blob> Blob::slice(long long start, long long end, const String& contentType) const
{
    unsigned long long sliceMemoryCost = 0;
    if (auto totalMemoryCost = memoryCost()) {
        unsigned long long positiveStart = start > 0 ? std::min<unsigned long long>(start, totalMemoryCost) : totalMemoryCost - std::min<unsigned long long>(-start, totalMemoryCost);
        unsigned long long positiveEnd = end > 0 ? std::min<unsigned long long>(end, totalMemoryCost) : totalMemoryCost - std::min<unsigned long long>(-end, totalMemoryCost);
        if (positiveStart < positiveEnd)
            sliceMemoryCost = positiveEnd - positiveStart;
        ASSERT(sliceMemoryCost <= totalMemoryCost);
    }
    Ref blob = adoptRef(*new Blob(protect(scriptExecutionContext()), m_internalURL, start, end, sliceMemoryCost, contentType));
    blob->suspendIfNeeded();
    return blob;
}

unsigned long long Blob::size() const
{
    if (!m_size) {
        // FIXME: JavaScript cannot represent sizes as large as unsigned long long, we need to
        // come up with an exception to throw if file size is not representable.
        unsigned long long actualSize = ThreadableBlobRegistry::blobSize(m_internalURL);
        m_size = isInBounds<long long>(actualSize) ? actualSize : 0;
    }

    return *m_size;
}

bool Blob::isValidContentType(const String& contentType)
{
    // FIXME: Do we really want to treat the empty string and null string as valid content types?
    unsigned length = contentType.length();
    for (unsigned i = 0; i < length; ++i) {
        if (contentType[i] < 0x20 || contentType[i] > 0x7e)
            return false;
    }
    return true;
}

String Blob::normalizedContentType(const String& contentType)
{
    if (!isValidContentType(contentType))
        return emptyString();
    return contentType.convertToASCIILowercase();
}

void Blob::loadBlob(FileReaderLoader::ReadType readType, Function<void(BlobLoader&)>&& completionHandler)
{
    Ref blobLoader = BlobLoader::create([pendingActivity = makePendingActivity(*this), completionHandler = WTF::move(completionHandler)](BlobLoader& blobLoader) mutable {
        completionHandler(blobLoader);
        pendingActivity->object().m_blobLoaders.take(&blobLoader);
    });

    blobLoader->start(*this, protect(scriptExecutionContext()).get(), readType);

    if (blobLoader->isLoading())
        m_blobLoaders.add(WTF::move(blobLoader));
}

void Blob::text(Ref<DeferredPromise>&& promise)
{
    loadBlob(FileReaderLoader::ReadAsUTF8Text, [promise = WTF::move(promise)](BlobLoader& blobLoader) mutable {
        if (auto optionalErrorCode = blobLoader.errorCode()) {
            promise->reject(Exception { *optionalErrorCode });
            return;
        }
        promise->resolve<IDLDOMString>(blobLoader.stringResult());
    });
}

static ExceptionOr<Ref<JSC::ArrayBuffer>> arrayBufferFromBlobLoader(BlobLoader& blobLoader)
{
    if (auto optionalErrorCode = blobLoader.errorCode())
        return Exception { *optionalErrorCode };
    RefPtr arrayBuffer = blobLoader.arrayBufferResult();
    if (!arrayBuffer)
        return Exception { ExceptionCode::InvalidStateError };
    return arrayBuffer.releaseNonNull();
}

void Blob::arrayBuffer(DOMPromiseDeferred<IDLArrayBuffer>&& promise)
{
    loadBlob(FileReaderLoader::ReadAsArrayBuffer, [promise = WTF::move(promise)](BlobLoader& blobLoader) mutable {
        promise.settle(arrayBufferFromBlobLoader(blobLoader));
    });
}

void Blob::getArrayBuffer(CompletionHandler<void(ExceptionOr<Ref<JSC::ArrayBuffer>>)>&& completionHandler)
{
    loadBlob(FileReaderLoader::ReadAsArrayBuffer, [completionHandler = WTF::move(completionHandler)](BlobLoader& blobLoader) mutable {
        completionHandler(arrayBufferFromBlobLoader(blobLoader));
    });
}

void Blob::bytes(Ref<DeferredPromise>&& promise)
{
    loadBlob(FileReaderLoader::ReadAsArrayBuffer, [promise = WTF::move(promise)](BlobLoader& blobLoader) mutable {
        auto arrayBuffer = arrayBufferFromBlobLoader(blobLoader);
        if (arrayBuffer.hasException()) {
            promise->reject(arrayBuffer.releaseException());
            return;
        }
        Ref view = Uint8Array::create(arrayBuffer.releaseReturnValue());
        promise->resolve<IDLUint8Array>(WTF::move(view));
    });
}

ExceptionOr<Ref<ReadableStream>> Blob::stream()
{
    class BlobStreamSource : public FileReaderLoaderClient, public RefCounted<BlobStreamSource> {
    public:
        static Ref<BlobStreamSource> create(ScriptExecutionContext& scriptExecutionContext, Blob& blob)
        {
            return adoptRef(*new BlobStreamSource(scriptExecutionContext, blob));
        }

        // FileReaderLoaderClient.
        void ref() const final { RefCounted::ref(); }
        void deref() const final { RefCounted::deref(); }

        void pull(JSDOMGlobalObject& globalObject, ReadableByteStreamController& controller, Ref<DeferredPromise>&& promiseMoveIn)
        {
            Ref promise = WTF::move(promiseMoveIn);
            if (closeStreamIfNeeded(globalObject, controller, promise.get()))
                return;

            if (m_queue.isEmpty()) {
                m_promise = WTF::move(promise);
                m_controller = controller;
                return;
            }

            tryEnqueuing(m_queue.takeFirst().get(), controller, WTF::move(promise), &globalObject);
        }

        void cancel(Ref<DeferredPromise>&& promiseMoveIn)
        {
            const Ref promise = WTF::move(promiseMoveIn);
            m_loaderState = LoaderState::Cancelled;
            m_loader->cancel();
            m_queue.clear();
            m_promise = nullptr;
            m_controller = nullptr;

            promise->resolve();
        }

    private:
        BlobStreamSource(ScriptExecutionContext& scriptExecutionContext, Blob& blob)
            : m_loader(FileReaderLoader::create(FileReaderLoader::ReadType::ReadAsBinaryChunks, this))
        {
            m_loader->start(&scriptExecutionContext, blob);
        }

        // FileReaderLoaderClient
        void didStartLoading() final { }
        void didReceiveData() final { }
        void didReceiveBinaryChunk(const SharedBuffer& buffer) final
        {
            if (!m_promise) {
                m_queue.append(buffer.asFragmentedSharedBuffer());
                return;
            }

            RefPtr controller = m_controller.get();
            tryEnqueuing(buffer, controller.releaseNonNull(), m_promise.releaseNonNull(), nullptr);
        }

        void didFinishLoading() final
        {
            m_loaderState = LoaderState::Completed;

            if (m_queue.isEmpty())
                closeStreamIfPossible();
        }

        void didFail(ExceptionCode code) final
        {
            ASSERT(!m_exception);
            m_exception = Exception { code };

            m_loaderState = LoaderState::Completed;

            closeStreamIfPossible();
        }

        void closeStreamIfPossible()
        {
            RefPtr promise = std::exchange(m_promise, { });
            if (!promise)
                return;

            RefPtr controller = m_controller.get();
            auto* globalObject = protect(controller->stream())->globalObject();
            if (!globalObject)
                return;

            closeStream(*globalObject, *controller, *promise);
        }

        bool closeStreamIfNeeded(JSDOMGlobalObject& globalObject, ReadableByteStreamController& controller, DeferredPromise& promise)
        {
            if (m_loaderState != LoaderState::Completed || !m_queue.isEmpty())
                return false;

            closeStream(globalObject, controller, promise);
            return true;
        }

        void closeStream(JSDOMGlobalObject& globalObject, ReadableByteStreamController& controller, DeferredPromise& promise)
        {
            if (m_exception) {
                controller.error(globalObject, *m_exception);
                promise.resolve();
                return;
            }

            controller.closeAndRespondToPendingPullIntos(globalObject);
            promise.resolve();
        }

        void tryEnqueuing(const FragmentedSharedBuffer& sharedBuffer, ReadableByteStreamController& controller, Ref<DeferredPromise>&& promise, JSDOMGlobalObject* globalObject)
        {
            auto scope = makeScopeExit([promise = WTF::move(promise)] {
                promise->resolve();
            });

            if (!globalObject) {
                globalObject = protect(controller.stream())->globalObject();
                if (!globalObject)
                    return;
            }

            RefPtr buffer = sharedBuffer.tryCreateArrayBuffer();
            if (!buffer) {
                controller.error(*globalObject, Exception { ExceptionCode::OutOfMemoryError, "Unable to create buffer"_s });
                return;
            }

            auto result = controller.enqueue(*globalObject, *buffer);
            if (result.hasException())
                controller.error(*globalObject, result.releaseException());
        }

        const Ref<FileReaderLoader> m_loader;
        Deque<Ref<FragmentedSharedBuffer>> m_queue;
        std::optional<Exception> m_exception;
        enum class LoaderState : uint8_t { Started, Completed, Cancelled };
        LoaderState m_loaderState { LoaderState::Started };
        RefPtr<DeferredPromise> m_promise;
        WeakPtr<ReadableByteStreamController> m_controller;
    };

    RefPtr context = scriptExecutionContext();
    auto* globalObject = context ? context->globalObject() : nullptr;
    if (!globalObject)
        return Exception { ExceptionCode::InvalidStateError };

    Ref source = BlobStreamSource::create(*context, *this);
    ReadableByteStreamController::PullAlgorithm pullAlgorithm = [source](auto& globalObject, auto&& controller) {
        auto [promise, deferred] = createPromiseAndWrapper(globalObject);
        source->pull(globalObject, controller, WTF::move(deferred));
        return promise;
    };

    ReadableByteStreamController::CancelAlgorithm cancelAlgorithm = [source](auto& globalObject, auto&&, auto&&) {
        auto [promise, deferred] = createPromiseAndWrapper(globalObject);
        source->cancel(WTF::move(deferred));
        return promise;
    };

    return ReadableStream::createReadableByteStream(*downcast<JSDOMGlobalObject>(globalObject), WTF::move(pullAlgorithm), WTF::move(cancelAlgorithm), {
        .isSourceReachableFromOpaqueRoot = ReadableStream::IsSourceReachableFromOpaqueRoot::Yes
    });
}

#if ASSERT_ENABLED
bool Blob::isNormalizedContentType(const String& contentType)
{
    // FIXME: Do we really want to treat the empty string and null string as valid content types?
    unsigned length = contentType.length();
    for (size_t i = 0; i < length; ++i) {
        if (contentType[i] < 0x20 || contentType[i] > 0x7e)
            return false;
        if (isASCIIUpper(contentType[i]))
            return false;
    }
    return true;
}

bool Blob::isNormalizedContentType(const ASCIICString& contentType)
{
    // FIXME: Do we really want to treat the empty string and null string as valid content types?
    for (auto character : contentType.span()) {
        if (character < 0x20 || character > 0x7e)
            return false;
        if (isASCIIUpper(character))
            return false;
    }
    return true;
}
#endif // ASSERT_ENABLED

URLRegistry& Blob::registry() const
{
    return BlobURLRegistry::registry();
}

URLKeepingBlobAlive Blob::handle() const
{
    return { m_internalURL };
}

WebCoreOpaqueRoot root(Blob* blob)
{
    return WebCoreOpaqueRoot { blob };
}

} // namespace WebCore
