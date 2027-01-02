/*
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) 2013-2020 Apple Inc. All rights reserved.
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
#include "BlobRegistryImpl.h"

#include "BlobData.h"
#include "BlobPart.h"
#include "BlobResourceHandle.h"
#include "BlobURL.h"
#include "Logging.h"
#include "PolicyContainer.h"
#include "ResourceError.h"
#include "ResourceHandle.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "SecurityOriginData.h"
#include <wtf/CompletionHandler.h>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/WorkQueue.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BlobRegistryImpl);

BlobRegistryImpl::~BlobRegistryImpl() = default;

static Ref<ResourceHandle> createBlobResourceHandle(const ResourceRequest& request, ResourceHandleClient* client)
{
    return blobRegistry()->blobRegistryImpl()->createResourceHandle(request, client);
}

static void loadBlobResourceSynchronously(NetworkingContext*, const ResourceRequest& request, StoredCredentialsPolicy, ResourceError& error, ResourceResponse& response, Vector<uint8_t>& data)
{
    // This seems like it is only used from WebKitLegacy, so it does not support blob registry partitioning
    RefPtr blobData = blobRegistry()->blobRegistryImpl()->blobDataFromURL(request.url());
    BlobResourceHandle::loadResourceSynchronously(blobData.get(), request, error, response, data);
}

static void registerBlobResourceHandleConstructor()
{
    static bool didRegister = false;
    if (!didRegister) {
        AtomString blob = "blob"_s;
        ResourceHandle::registerBuiltinConstructor(blob, createBlobResourceHandle);
        ResourceHandle::registerBuiltinSynchronousLoader(blob, loadBlobResourceSynchronously);
        didRegister = true;
    }
}

Ref<ResourceHandle> BlobRegistryImpl::createResourceHandle(const ResourceRequest& request, ResourceHandleClient* client)
{
    // This seems like it is only used from WebKitLegacy, so it does not support blob registry partitioning
    Ref handle = BlobResourceHandle::createAsync(protect(blobDataFromURL(request.url())), request, client);
    handle->start();
    return handle;
}

void BlobRegistryImpl::appendStorageItems(BlobData* blobData, const BlobDataItemList& items, long long offset, long long length)
{
    ASSERT(length != BlobDataItem::toEndOfFile);

    size_t itemsIndex = 0;
    if (offset) {
        for (; itemsIndex < items.size(); ++itemsIndex) {
            auto& item = items[itemsIndex];
            if (offset >= item.length())
                offset -= item.length();
            else
                break;
        }
    }

    for (; itemsIndex < items.size() && length > 0; ++itemsIndex) {
        auto& item = items[itemsIndex];
        long long currentLength = item.length() - offset;
        long long newLength = currentLength > length ? length : currentLength;
        WTF::switchOn(item,
            [&](DataSegment& data) {
                blobData->appendData(data, item.offset() + offset, newLength);
            },
            [&](BlobDataFileReference& file) {
                blobData->appendFile(file, item.offset() + offset, newLength);
            }
        );
        length -= newLength;
        offset = 0;
    }
    ASSERT(!length);
}

void BlobRegistryImpl::registerInternalFileBlobURL(const URL& url, Ref<BlobDataFileReference>&& file, const String& contentType)
{
    RELEASE_ASSERT(isMainThread());
    registerBlobResourceHandleConstructor();

    auto blobData = BlobData::create(contentType);
    blobData->appendFile(WTF::move(file));
    addBlobData(url.string(), WTF::move(blobData));
}

static FileSystem::MappedFileData storeInMappedFileData(const String& path, std::span<const uint8_t> data)
{
    auto mappedFileData = FileSystem::createMappedFileData(path.impl(), data.size());
    if (!mappedFileData)
        return { };
    FileSystem::deleteFile(path.impl());

    memcpySpan(mappedFileData.mutableSpan(), data);

    FileSystem::finalizeMappedFileData(mappedFileData, data.size());
    return mappedFileData;
}

static WorkQueue& registryQueueSingleton()
{
    static NeverDestroyed<Ref<WorkQueue>> workQueue(WorkQueue::create("BlobRegistryImpl Data Queue"_s));
    return workQueue.get();
}

Ref<DataSegment> BlobRegistryImpl::createDataSegment(Vector<uint8_t>&& movedData, BlobData& blobData)
{
    ASSERT(isMainThread());

    auto data = VectorDataSegment::create(WTF::move(movedData));
    if (m_fileDirectory.isEmpty())
        return data;

    static uint64_t blobMappingFileCounter;

    String filePath = FileSystem::pathByAppendingComponent(m_fileDirectory, makeString("mapping-file-"_s, ++blobMappingFileCounter, ".blob"_s));
    registryQueueSingleton().dispatch([blobData = Ref { blobData }, data, filePath = WTF::move(filePath)] mutable {
        auto mappedFileData = storeInMappedFileData(filePath, data->span());
        if (!mappedFileData)
            return;
        ASSERT(mappedFileData.size() == data->size());
        callOnMainThread([blobData = WTF::move(blobData), data = WTF::move(data), newData = MappedFileDataSegment::create(WTF::move(mappedFileData))] mutable {
            blobData->replaceData(data.get(), WTF::move(newData));
        });
    });
    return data;
}

void BlobRegistryImpl::registerInternalBlobURL(const URL& url, Vector<BlobPart>&& blobParts, const String& contentType)
{
    RELEASE_ASSERT(isMainThread());
    registerBlobResourceHandleConstructor();

    auto blobData = BlobData::create(contentType);

    // The blob data is stored in the "canonical" way. That is, it only contains a list of Data and File items.
    // 1) The Data item is denoted by the raw data and the range.
    // 2) The File item is denoted by the file path, the range and the expected modification time.
    // 3) The URL item is denoted by the URL, the range and the expected modification time.
    // All the Blob items in the passing blob data are resolved and expanded into a set of Data and File items.

    for (BlobPart& part : blobParts) {
        switch (part.type()) {
        case BlobPart::Type::Data: {
            blobData->appendData(createDataSegment(part.takeData(), blobData));
            break;
        }
        case BlobPart::Type::Blob: {
            String partURLKey = part.url().string();
            if (partURLKey.isNull())
                break;
            if (RefPtr blob = m_blobs.get(partURLKey))
                blobData->m_items.appendVector(blob->items());
            break;
        }
        }
    }

    addBlobData(url.string(), WTF::move(blobData));
}

void BlobRegistryImpl::registerBlobURL(const URL& url, const URL& srcURL, const PolicyContainer& policyContainer, const std::optional<SecurityOriginData>& topOrigin)
{
    registerBlobURLOptionallyFileBacked(url, srcURL, nullptr, { }, policyContainer, topOrigin);
}

void BlobRegistryImpl::registerInternalBlobURLOptionallyFileBacked(const URL& url, const URL& srcURL, RefPtr<BlobDataFileReference>&& file, const String& contentType, const PolicyContainer& policyContainer)
{
    registerBlobURLOptionallyFileBacked(url, srcURL, WTF::move(file), contentType, policyContainer);
}

void BlobRegistryImpl::registerBlobURLOptionallyFileBacked(const URL& url, const URL& srcURL, RefPtr<BlobDataFileReference>&& fileMoveIn, const String& contentType, const PolicyContainer& policyContainer, const std::optional<SecurityOriginData>& topOrigin)
{
    RefPtr file = WTF::move(fileMoveIn);
    RELEASE_ASSERT(isMainThread());
    ASSERT(BlobURL::isInternalURL(url) || topOrigin);
    registerBlobResourceHandleConstructor();

    if (RefPtr src = blobDataFromURL(srcURL)) {
        if (src->policyContainer() == policyContainer)
            addBlobData(url.string(), src.releaseNonNull(), topOrigin);
        else {
            Ref clone = src->clone();
            clone->setPolicyContainer(policyContainer);
            addBlobData(url.string(), WTF::move(clone), topOrigin);
        }
        return;
    }

    if (!file || file->path().isEmpty())
        return;

    auto backingFile = BlobData::create(contentType);
    backingFile->appendFile(file.releaseNonNull());
    backingFile->setPolicyContainer(policyContainer);

    addBlobData(url.string(), WTF::move(backingFile), topOrigin);
}

void BlobRegistryImpl::registerInternalBlobURLForSlice(const URL& url, const URL& srcURL, long long start, long long end, const String& contentType)
{
    RELEASE_ASSERT(isMainThread());
    RefPtr originalData = blobDataFromURL(srcURL);
    if (!originalData)
        return;

    unsigned long long originalSize = 0;
    for (auto& item : originalData->items())
        originalSize += item.length();

    // Convert the negative value that is used to select from the end.
    if (start < 0)
        start = start + originalSize;
    if (end < 0)
        end = end + originalSize;

    // Clamp the range if it exceeds the size limit.
    if (start < 0)
        start = 0;
    if (end < 0)
        end = 0;
    if (static_cast<unsigned long long>(start) >= originalSize) {
        start = 0;
        end = 0;
    } else if (end < start)
        end = start;
    else if (static_cast<unsigned long long>(end) > originalSize)
        end = originalSize;

    unsigned long long newLength = end - start;
    auto newData = BlobData::create(contentType);

    appendStorageItems(newData.ptr(), originalData->items(), start, newLength);

    addBlobData(url.string(), WTF::move(newData));
}

void BlobRegistryImpl::unregisterBlobURL(const URL& url, const std::optional<WebCore::SecurityOriginData>& topOrigin)
{
    RELEASE_ASSERT(isMainThread());
    String urlKey = url.string();
    if (urlKey.isNull())
        return;
    ASSERT(BlobURL::isInternalURL(url) || topOrigin);
    if (topOrigin && topOrigin != m_allowedBlobURLTopOrigins.get(urlKey)) {
        RELEASE_LOG_ERROR(Network, "BlobRegistryImpl::unregisterBlobURL: (%p) Rejecting unregistering blob URL with incorrect top origin.", this);
        return;
    }
    if (!m_blobReferences.remove(urlKey))
        return;
    m_blobs.remove(urlKey);
    m_allowedBlobURLTopOrigins.remove(urlKey);
}

BlobData* BlobRegistryImpl::blobDataFromURL(const URL& url, const std::optional<SecurityOriginData>& topOrigin) const
{
    RELEASE_ASSERT(isMainThread());
    String urlKey = url.stringWithoutFragmentIdentifier();
    if (urlKey.isNull())
        return nullptr;
    if (topOrigin && topOrigin != m_allowedBlobURLTopOrigins.get(urlKey)) {
        RELEASE_LOG_ERROR(Network, "BlobRegistryImpl::blobDataFromURL: (%p) Requested blob URL with incorrect top origin.", this);
        return nullptr;
    }
    return m_blobs.get(urlKey);
}

String BlobRegistryImpl::blobType(const URL& url)
{
    RELEASE_ASSERT(isMainThread());
    if (RefPtr data = blobDataFromURL(url))
        return data->contentType();
    return emptyString();
}

unsigned long long BlobRegistryImpl::blobSize(const URL& url)
{
    RELEASE_ASSERT(isMainThread());
    RefPtr data = blobDataFromURL(url);
    if (!data)
        return 0;

    unsigned long long result = 0;
    for (const BlobDataItem& item : data->items())
        result += item.length();

    return result;
}

static WorkQueue& blobUtilityQueueSingleton()
{
    static NeverDestroyed<Ref<WorkQueue>> queue(WorkQueue::create("org.webkit.BlobUtility"_s, WorkQueue::QOS::Utility));
    return queue.get();
}

bool BlobRegistryImpl::populateBlobsForFileWriting(const Vector<String>& blobURLs, Vector<BlobForFileWriting>& blobsForWriting)
{
    for (auto& url : blobURLs) {
        blobsForWriting.append({ .blobURL = url, .items = { } });

        RefPtr blobData = blobDataFromURL({ { }, url.impl() });
        if (!blobData)
            return false;

        for (auto& item : blobData->items()) {
            auto filePathOrDataBuffer = WTF::switchOn(item,
                [](DataSegment& data) -> Variant<String, Ref<DataSegment>> {
                    return Ref { data };
                },
                [](BlobDataFileReference& file) -> Variant<String, Ref<DataSegment>> {
                    return file.path();
                }
            );
            blobsForWriting.last().items.append({
                .filePathOrDataBuffer = WTF::move(filePathOrDataBuffer),
                .offset = static_cast<uint64_t>(item.offset()),
                .length = static_cast<uint64_t>(item.length())
            });
        }
    }
    return true;
}

static bool appendFileRangeToFile(const String& sourcePath, uint64_t offset, uint64_t length, FileSystem::FileHandle& file)
{
    auto source = FileSystem::openFile(sourcePath.impl(), FileSystem::FileOpenMode::Read);
    if (!source)
        return false;

    if (offset && source.seek(static_cast<int64_t>(offset), FileSystem::FileSeekOrigin::Beginning) != offset)
        return false;

    static constexpr uint64_t bufferSize = 1 << 19;
    Vector<uint8_t> buffer(std::min(bufferSize, length));
    while (length) {
        auto chunk = buffer.mutableSpan().first(std::min<uint64_t>(buffer.size(), length));
        auto readBytes = source.read(chunk);
        if (!readBytes || !*readBytes)
            return false;

        if (file.write(chunk.first(*readBytes)) != *readBytes)
            return false;

        length -= *readBytes;
    }
    return true;
}

static bool writeItemsToFile(const Vector<BlobRegistryImpl::BlobItemForFileWriting>& items, FileSystem::FileHandle& file, const String& path)
{
    if (path.isEmpty() || !file) {
        LOG_ERROR("Failed to open temporary file for writing a Blob");
        return false;
    }

    for (auto& item : items) {
        bool success = WTF::switchOn(item.filePathOrDataBuffer,
            [&](const String& filePath) {
                if (!appendFileRangeToFile(filePath, item.offset, item.length, file)) {
                    LOG_ERROR("Failed copying File contents to a Blob temporary file (%s to %s)", filePath, path);
                    return false;
                }
                return true;
            },
            [&](const Ref<DataSegment>& segment) {
                auto data = segment->span().subspan(item.offset, item.length);
                if (file.write(data) != data.size()) {
                    LOG_ERROR("Failed writing a Blob to temporary file");
                    return false;
                }
                return true;
            }
        );
        if (!success)
            return false;
    }
    return true;
}

void BlobRegistryImpl::writeBlobsToTemporaryFilesForIndexedDB(const Vector<String>& blobURLs, CompletionHandler<void(Vector<String>&& filePaths)>&& completionHandler)
{
    Vector<BlobForFileWriting> blobsForWriting;
    if (!populateBlobsForFileWriting(blobURLs, blobsForWriting)) {
        completionHandler({ });
        return;
    }

    blobUtilityQueueSingleton().dispatch([blobsForWriting = WTF::move(blobsForWriting), completionHandler = WTF::move(completionHandler)]() mutable {
        Vector<String> filePaths;
        for (auto& blob : blobsForWriting) {
            auto [tempFilePath, file] = FileSystem::openTemporaryFile("Blob"_s);
            if (!writeItemsToFile(blob.items, file, tempFilePath.get())) {
                filePaths.clear();
                break;
            }
            filePaths.append(WTF::move(tempFilePath));
        }

        callOnMainThread([completionHandler = WTF::move(completionHandler), filePaths = WTF::move(filePaths)] () mutable {
            completionHandler(WTF::move(filePaths));
        });
    });
}

Vector<Ref<BlobDataFileReference>> BlobRegistryImpl::filesInBlob(const URL& url, const std::optional<SecurityOriginData>& topOrigin) const
{
    RefPtr blobData = blobDataFromURL(url, topOrigin);
    if (!blobData)
        return { };

    Vector<Ref<BlobDataFileReference>> result;
    for (auto& item : blobData->items()) {
        WTF::switchOn(item,
            [](const DataSegment&) { },
            [&](BlobDataFileReference& file) {
                result.append(file);
            }
        );
    }

    return result;
}

void BlobRegistryImpl::addBlobData(const String& url, Ref<BlobData>&& blobData, const std::optional<WebCore::SecurityOriginData>& topOrigin)
{
    if (url.isNull())
        return;
    ASSERT(BlobURL::isInternalURL(URL { { }, url.impl() }) || topOrigin);
    auto addResult = m_blobs.set(url, WTF::move(blobData));
    if (!addResult.isNewEntry)
        return;
    m_blobReferences.add(url);
    if (topOrigin)
        m_allowedBlobURLTopOrigins.set(url, *topOrigin);
}

void BlobRegistryImpl::registerBlobURLHandle(const URL& url, const std::optional<WebCore::SecurityOriginData>& topOrigin)
{
    String urlKey = url.stringWithoutFragmentIdentifier();
    if (urlKey.isNull())
        return;
    ASSERT(BlobURL::isInternalURL(url) || topOrigin);
    if (!m_blobs.contains(urlKey))
        return;
    if (topOrigin && topOrigin != m_allowedBlobURLTopOrigins.get(urlKey)) {
        RELEASE_LOG_ERROR(Network, "BlobRegistryImpl::registerBlobURLHandle: (%p) Rejecting registering blob URL handle with incorrect top origin", this);
        return;
    }
    m_blobReferences.add(urlKey);
}

void BlobRegistryImpl::unregisterBlobURLHandle(const URL& url, const std::optional<WebCore::SecurityOriginData>& topOrigin)
{
    String urlKey = url.stringWithoutFragmentIdentifier();
    if (urlKey.isNull())
        return;
    ASSERT(BlobURL::isInternalURL(url) || topOrigin);
    if (topOrigin && topOrigin != m_allowedBlobURLTopOrigins.get(urlKey)) {
        RELEASE_LOG_ERROR(Network, "BlobRegistryImpl::unregisterBlobURLHandle: (%p) Rejecting unregistering blob URL handle with incorrect top origin", this);
        return;
    }
    if (!m_blobReferences.remove(urlKey))
        return;
    m_blobs.remove(urlKey);
    m_allowedBlobURLTopOrigins.remove(urlKey);
}

} // namespace WebCore
