/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include "CacheStorageDiskStore.h"

#include "CacheStorageRecord.h"
#include "Logging.h"
#include "NetworkCacheCoders.h"
#include <WebCore/DOMCacheEngine.h>
#include <WebCore/ResourceResponse.h>
#include <wtf/Borrow.h>
#include <wtf/PageBlock.h>
#include <wtf/RefCounted.h>
#include <wtf/Scope.h>
#include <wtf/persistence/PersistentCoders.h>
#include <wtf/persistence/PersistentDecoder.h>
#include <wtf/persistence/PersistentEncoder.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringToIntegerConversion.h>

namespace WebKit {

static constexpr auto saltFileName = "salt"_s;
static constexpr auto versionDirectoryPrefix = "Version "_s;
static constexpr auto recordsDirectoryName = "Records"_s;
static constexpr auto blobsDirectoryName = "Blobs"_s;
static constexpr auto blobSuffix = "-blob"_s;
static const unsigned currentVersion = 19;

std::span<const uint8_t> CacheStorageDiskStore::SafeFileData::span() const LIFETIME_BOUND
{
    return WTF::switchOn(data,
        [](const std::monostate&) { return std::span<const uint8_t> { }; },
        [](const FileSystem::MappedFileData& mapped) { return mapped.span(); },
        [](const Vector<uint8_t>& vector) { return vector.span(); }
    );
}

RefPtr<WebCore::SharedBuffer> CacheStorageDiskStore::SafeFileData::convertToSharedBuffer() &&
{
    return WTF::switchOn(WTF::move(data),
        [](std::monostate&&) -> RefPtr<WebCore::SharedBuffer> { return nullptr; },
        [](FileSystem::MappedFileData&& mapped) -> RefPtr<WebCore::SharedBuffer> { return WebCore::SharedBuffer::create(WTF::move(mapped)); },
        [](Vector<uint8_t>&& vector) -> RefPtr<WebCore::SharedBuffer> { return WebCore::SharedBuffer::create(WTF::move(vector)); }
    );
}

CacheStorageDiskStore::SafeFileData::operator bool() const
{
    return !std::holds_alternative<std::monostate>(data);
}

CacheStorageDiskStore::SafeFileData CacheStorageDiskStore::SafeFileData::read(StringImpl* filePath)
{
    bool canMapFile = true;
    if (!FileSystem::isSafeToUseMemoryMapForPath(filePath)) {
        canMapFile = FileSystem::makeSafeToUseMemoryMapForPath(filePath);
        RELEASE_LOG_ERROR_IF(!canMapFile, CacheStorage, "CacheStorageDiskStore::SafeFileData::read fails to mark file %" SENSITIVE_LOG_STRING " as safe to use for mmap", makeUTF8CString(filePath));
    }

    // Try memory mapping first if it's safe to do so.
    if (canMapFile) {
        if (auto mapped = FileSystem::mapFile(filePath, FileSystem::MappedFileMode::Private))
            return { WTF::move(*mapped) };
    }

    // Fall back to reading entire file if mmap is not safe or failed.
    if (auto readData = FileSystem::readEntireFile(filePath))
        return { WTF::move(*readData) };

    return { std::monostate() };
}

static bool shouldStoreBodyAsBlob(const Vector<uint8_t>& bodyData)
{
    return bodyData.size() > WTF::pageSize();
}

static SHA1::Digest computeSHA1(std::span<const uint8_t> span, FileSystem::Salt salt)
{
    SHA1 sha1;
    sha1.addBytes(salt);
    sha1.addBytes(span);
    SHA1::Digest digest;
    sha1.computeHash(digest);
    return digest;
}

static RefPtr<StringImpl> recordFilePathWithDirectory(StringImpl* directory, const NetworkCache::Key& key)
{
    return FileSystem::pathByAppendingComponents(directory, std::initializer_list<StringView>({ key.partitionHashAsString(), key.type(), key.hashAsString() }));
}

struct RecordMetaData {
    RecordMetaData() = default;
    explicit RecordMetaData(const NetworkCache::Key& key)
        : cacheStorageVersion(currentVersion)
        , key(key)
    { }

    unsigned cacheStorageVersion { 0 };
    NetworkCache::Key key;
    WallTime timeStamp;
    SHA1::Digest headerHash;
    uint64_t headerSize { 0 };
    SHA1::Digest bodyHash;
    uint64_t bodySize { 0 };
    bool isBodyInline { false };
    uint64_t headerOffset { 0 };
};

struct RecordHeader {
    double insertionTime { 0 };
    uint64_t size { 0 };
    WebCore::FetchHeaders::Guard requestHeadersGuard { WebCore::FetchHeaders::Guard::None };
    WebCore::ResourceRequest request;
    WebCore::FetchOptions options;
    RefPtr<StringImpl> referrer;
    WebCore::FetchHeaders::Guard responseHeadersGuard { WebCore::FetchHeaders::Guard::None };
    WebCore::ResourceResponse::CrossThreadData responseData;
    uint64_t responseBodySize { 0 };
};

struct StoredRecordInformation {
    CacheStorageRecordInformation info;
    RecordMetaData metaData;
    RecordHeader header;
};

Ref<CacheStorageDiskStore> CacheStorageDiskStore::create(StringImpl* cacheName, StringImpl* path, Ref<WorkQueue>&& queue)
{
    return adoptRef(*new CacheStorageDiskStore(cacheName, path, WTF::move(queue)));
}

CacheStorageDiskStore::CacheStorageDiskStore(StringImpl* cacheName, StringImpl* path, Ref<WorkQueue>&& queue)
    : m_cacheName(cacheName)
    , m_path(path)
    , m_salt(valueOrDefault(FileSystem::readOrMakeSalt(saltFilePath())))
    , m_callbackQueue(WTF::move(queue))
    , m_ioQueue(WorkQueue::create("com.apple.WebKit.CacheStorageCache"_s))
{
    ASSERT(!isEmpty(m_cacheName));
    ASSERT(!isEmpty(m_path));
}

RefPtr<StringImpl> CacheStorageDiskStore::versionDirectoryPath() const
{
    return FileSystem::pathByAppendingComponent(m_path, makeString(versionDirectoryPrefix, currentVersion));
}

RefPtr<StringImpl> CacheStorageDiskStore::saltFilePath() const
{
    return FileSystem::pathByAppendingComponent(versionDirectoryPath(), saltFileName);
}

RefPtr<StringImpl> CacheStorageDiskStore::recordsDirectoryPath() const
{
    return FileSystem::pathByAppendingComponent(versionDirectoryPath(), recordsDirectoryName);
}

RefPtr<StringImpl> CacheStorageDiskStore::recordFilePath(const NetworkCache::Key& key) const
{
    return recordFilePathWithDirectory(recordsDirectoryPath(), key);
}

RefPtr<StringImpl> CacheStorageDiskStore::recordBlobFilePath(StringImpl* recordPath) const
{
    return makeString(recordPath, blobSuffix);
}

RefPtr<StringImpl> CacheStorageDiskStore::blobsDirectoryPath() const
{
    return FileSystem::pathByAppendingComponent(versionDirectoryPath(), blobsDirectoryName);
}

RefPtr<StringImpl> CacheStorageDiskStore::blobFilePath(StringImpl* blobFileName) const
{
    return FileSystem::pathByAppendingComponent(blobsDirectoryPath(), blobFileName);
}

static std::optional<RecordMetaData> decodeRecordMetaData(std::span<const uint8_t> fileData)
{
    WTF::Persistence::Decoder decoder(fileData);
    RecordMetaData metaData;
    std::optional<unsigned> cacheStorageVersion;
    decoder >> cacheStorageVersion;
    if (!cacheStorageVersion)
        return std::nullopt;
    metaData.cacheStorageVersion = WTF::move(*cacheStorageVersion);

    std::optional<NetworkCache::Key> key;
    decoder >> key;
    if (!key)
        return std::nullopt;
    metaData.key = WTF::move(*key);

    std::optional<WallTime> timeStamp;
    decoder >> timeStamp;
    if (!timeStamp)
        return std::nullopt;
    metaData.timeStamp = WTF::move(*timeStamp);

    std::optional<SHA1::Digest> headerHash;
    decoder >> headerHash;
    if (!headerHash)
        return std::nullopt;
    metaData.headerHash = WTF::move(*headerHash);

    std::optional<uint64_t> headerSize;
    decoder >> headerSize;
    if (!headerSize)
        return std::nullopt;
    metaData.headerSize = WTF::move(*headerSize);

    std::optional<SHA1::Digest> bodyHash;
    decoder >> bodyHash;
    if (!bodyHash)
        return std::nullopt;
    metaData.bodyHash = WTF::move(*bodyHash);

    std::optional<uint64_t> bodySize;
    decoder >> bodySize;
    if (!bodySize)
        return std::nullopt;
    metaData.bodySize = WTF::move(*bodySize);

    std::optional<bool> isBodyInline;
    decoder >> isBodyInline;
    if (!isBodyInline)
        return std::nullopt;
    metaData.isBodyInline = WTF::move(*isBodyInline);

    if (!decoder.verifyChecksum())
        return std::nullopt;

    metaData.headerOffset = decoder.currentOffset();
    return metaData;
}

static std::optional<RecordHeader> decodeRecordHeader(std::span<const uint8_t> headerData)
{
    WTF::Persistence::Decoder decoder(headerData);
    std::optional<double> insertionTime;
    decoder >> insertionTime;
    if (!insertionTime)
        return std::nullopt;

    std::optional<uint64_t> size;
    decoder >> size;
    if (!size)
        return std::nullopt;

    std::optional<WebCore::FetchHeaders::Guard> requestHeadersGuard;
    decoder >> requestHeadersGuard;
    if (!requestHeadersGuard)
        return std::nullopt;

    std::optional<WebCore::ResourceRequest> request;
    decoder >> request;
    if (!request)
        return std::nullopt;

    WebCore::FetchOptions options;
    if (!WebCore::FetchOptions::decodePersistent(decoder, options))
        return std::nullopt;

    std::optional<RefPtr<StringImpl>> referrer;
    decoder >> referrer;
    if (!referrer)
        return std::nullopt;

    std::optional<WebCore::FetchHeaders::Guard> responseHeadersGuard;
    decoder >> responseHeadersGuard;
    if (!responseHeadersGuard)
        return std::nullopt;

    std::optional<bool> isNull;
    decoder >> isNull;
    if (!isNull || *isNull)
        return std::nullopt;

    std::optional<WebCore::ResourceResponse::CrossThreadData> responseData;
    decoder >> responseData;
    if (!responseData)
        return std::nullopt;

    std::optional<uint64_t> responseBodySize;
    decoder >> responseBodySize;
    if (!responseBodySize)
        return std::nullopt;

    if (!decoder.verifyChecksum())
        return std::nullopt;

    return RecordHeader {
        *insertionTime,
        *size,
        *requestHeadersGuard,
        WTF::move(*request),
        WTF::move(options),
        WTF::move(*referrer),
        *responseHeadersGuard,
        WTF::move(*responseData),
        WTF::move(*responseBodySize)
    };
}

static std::optional<StoredRecordInformation> readRecordInfoFromFileData(const FileSystem::Salt& salt, std::span<const uint8_t> fileData)
{
    if (!fileData.size())
        return std::nullopt;

    auto metaData = decodeRecordMetaData(fileData);
    if (!metaData)
        return std::nullopt;

    if (metaData->cacheStorageVersion != currentVersion || metaData->timeStamp > WallTime::now())
        return std::nullopt;

    auto headerData = fileData.subspan(metaData->headerOffset, metaData->headerSize);
    if (metaData->headerHash != computeSHA1(headerData, salt))
        return std::nullopt;

    auto header = decodeRecordHeader(headerData);
    if (!header)
        return std::nullopt;

    auto key = metaData->key;
    auto url = header->request.url();
    CacheStorageRecordInformation info { WTF::move(key), header->insertionTime, 0, 0, header->responseBodySize, WTF::move(url), false, { } };
    info.updateVaryHeaders(header->request, header->responseData);
    return StoredRecordInformation { info, WTF::move(*metaData), WTF::move(*header) };
}

std::optional<CacheStorageRecord> CacheStorageDiskStore::readRecordFromFileData(std::span<const uint8_t> buffer, SafeFileData&& blobBuffer)
{
    auto storedInfo = readRecordInfoFromFileData(m_salt, buffer);
    if (!storedInfo)
        return std::nullopt;

    std::optional<WebCore::DOMCacheEngine::ResponseBody> responseBody;
    if (storedInfo->metaData.isBodyInline) {
        size_t bodyOffset = storedInfo->metaData.headerOffset + storedInfo->metaData.headerSize;
        size_t bodySize = storedInfo->metaData.bodySize;
        if (bodyOffset + bodySize != buffer.size())
            return std::nullopt;

        auto bodyData = buffer.subspan(bodyOffset, bodySize);
        if (storedInfo->metaData.bodyHash != computeSHA1(bodyData, m_salt))
            return std::nullopt;

        // FIXME: avoid copying inline body data here, perhaps by adding offset support to
        // MappedFileData, or by taking a read-only virtual copy of bodyData.
        responseBody = WebCore::SharedBuffer::create(bodyData);
    } else {
        auto sharedBuffer = WTF::move(blobBuffer).convertToSharedBuffer();
        if (!sharedBuffer)
            return std::nullopt;

        if (storedInfo->metaData.bodyHash != computeSHA1(sharedBuffer->span(), m_salt))
            return std::nullopt;

        responseBody = sharedBuffer.releaseNonNull();
    }

    if (!responseBody)
        return std::nullopt;

    return CacheStorageRecord { storedInfo->info, storedInfo->header.requestHeadersGuard, storedInfo->header.request, storedInfo->header.options, storedInfo->header.referrer, storedInfo->header.responseHeadersGuard, WTF::move(storedInfo->header.responseData), storedInfo->header.responseBodySize, WTF::move(*responseBody) };
}

static void deleteOldVersionDirectories(StringImpl* path)
{
    for (auto& name : FileSystem::listDirectory(path)) {
        if (!startsWith(name, versionDirectoryPrefix))
            continue;
        auto version = parseInteger<unsigned>(StringView { name }.substring(versionDirectoryPrefix.length()));
        if (version && *version < currentVersion)
            FileSystem::deleteNonEmptyDirectory(FileSystem::pathByAppendingComponent(path, name));
    }
}

void CacheStorageDiskStore::readAllRecordInfosInternal(ReadAllRecordInfosCallback&& callback)
{
    m_ioQueue->dispatch([this, protectedThis = Ref { *this }, path = isolatedCopy(m_path), recordsDirectory = isolatedCopy(recordsDirectoryPath()), cacheName = isolatedCopy(m_cacheName), salt = m_salt, callback = WTF::move(callback)] mutable {
        deleteOldVersionDirectories(path);
        Vector<CacheStorageRecordInformation> recordInfos;
        const auto partitionNames = FileSystem::listDirectory(recordsDirectory);
        for (auto& partitionName : partitionNames) {
            auto partitionDirectoryPath = FileSystem::pathByAppendingComponent(recordsDirectory, partitionName);
            auto cacheDirectory = FileSystem::pathByAppendingComponent(partitionDirectoryPath, cacheName);
            for (auto& recordName : FileSystem::listDirectory(cacheDirectory)) {
                if (endsWith(recordName, blobSuffix))
                    continue;

                auto recordFile = FileSystem::pathByAppendingComponent(cacheDirectory, recordName);
                auto fileData = SafeFileData::read(recordFile);
                if (!fileData)
                    continue;

                if (auto storedRecordInfo = readRecordInfoFromFileData(salt, fileData.span()))
                    recordInfos.append(WTF::move(storedRecordInfo->info));
            }
        }
        m_callbackQueue->dispatch([protectedThis = WTF::move(protectedThis), recordInfos = crossThreadCopy(WTF::move(recordInfos)), callback = WTF::move(callback)]() mutable {
            callback(WTF::move(recordInfos));
        });
    });
}

void CacheStorageDiskStore::readAllRecordInfos(ReadAllRecordInfosCallback&& callback)
{
    readAllRecordInfosInternal(WTF::move(callback));
}

void CacheStorageDiskStore::readRecordsInternal(const Vector<CacheStorageRecordInformation>& recordInfos, ReadRecordsCallback&& callback)
{
    m_ioQueue->dispatch([this, protectedThis = Ref { *this }, directory = crossThreadCopy(recordsDirectoryPath()), recordInfos = crossThreadCopy(recordInfos), callback = WTF::move(callback)]() mutable {
        Vector<std::optional<CacheStorageRecord>> records;
        for (auto& recordInfo : borrow(recordInfos)) {
            auto recordFile = recordFilePathWithDirectory(directory, recordInfo.key());
            auto fileData = SafeFileData::read(recordFile);
            auto blobData = fileData ? SafeFileData::read(recordBlobFilePath(recordFile)) : SafeFileData { std::monostate() };

            auto record = readRecordFromFileData(fileData.span(), WTF::move(blobData));
            if (!record) {
                RELEASE_LOG(CacheStorage, "%p - CacheStorageDiskStore::readRecordsInternal fails to decode record from file", this);
                records.append(std::nullopt);
                continue;
            }

            if (recordInfo.insertionTime() != record->info.insertionTime() || recordInfo.size() != record->info.size() || recordInfo.url() != record->info.url()) {
                records.append(std::nullopt);
                continue;
            }

            if (!equal(recordFilePath(recordInfo.key()), recordFilePath(record->info.key()))) {
                records.append(std::nullopt);
                continue;
            }

            record->info.setIdentifier(recordInfo.identifier());
            record->info.setUpdateResponseCounter(recordInfo.updateResponseCounter());
            records.append(WTF::move(record));
        }

        m_callbackQueue->dispatch([protectedThis = WTF::move(protectedThis), records = crossThreadCopy(WTF::move(records)), callback = WTF::move(callback)]() mutable {
            callback(WTF::move(records));
        });
    });
}

void CacheStorageDiskStore::readRecords(const Vector<CacheStorageRecordInformation>& recordInfos, ReadRecordsCallback&& callback)
{
    readRecordsInternal(recordInfos, WTF::move(callback));
}

void CacheStorageDiskStore::deleteRecords(const Vector<CacheStorageRecordInformation>& recordInfos, WriteRecordsCallback&& callback)
{
    auto recordFiles = WTF::map(recordInfos, [&](auto recordInfo) {
        return recordFilePath(recordInfo.key());
    });

    m_ioQueue->dispatch([this, protectedThis = Ref { *this }, recordFiles = crossThreadCopy(WTF::move(recordFiles)), callback = WTF::move(callback)]() mutable {
        bool result = true;
        for (auto recordFile : borrow(recordFiles)) {
            FileSystem::deleteFile(recordBlobFilePath(recordFile));
            FileSystem::deleteFile(recordFile);
            // FIXME: we should probably stop writing and revert changes when result becomes false.
            if (FileSystem::fileExists(recordFile))
                result = false;
        }

        m_callbackQueue->dispatch([protectedThis = WTF::move(protectedThis), result, callback = WTF::move(callback)]() mutable {
            callback(WTF::move(result));
        });
    });
}

static Vector<uint8_t> encodeRecordHeader(CacheStorageRecord&& record)
{
    WTF::Persistence::Encoder encoder;
    encoder << record.info.insertionTime();
    encoder << record.info.size();
    encoder << record.requestHeadersGuard;
    encoder << record.request;
    record.options.encodePersistent(encoder);
    encoder << record.referrer;
    encoder << record.responseHeadersGuard;
    // isNull is needed as we switched from encoding ResourceResponse to encoding ResourceResponse::CrossThreadData,
    // and we don't want to change storage format on disk.
    bool isNull = false;
    encoder << isNull;
    encoder << record.responseData;
    encoder << record.responseBodySize;
    encoder.encodeChecksum();

    return { encoder.span() };
}

static Vector<uint8_t> encodeRecordBody(const WebCore::DOMCacheEngine::ResponseBody& body)
{
    return WTF::switchOn(body, [](const Ref<WebCore::FormData>& formData) {
        // FIXME: Store form data body.
        return Vector<uint8_t> { };
    }, [&](const Ref<WebCore::SharedBuffer>& buffer) {
        return Vector<uint8_t> { buffer->span() };
    }, [](const std::nullptr_t&) {
        return Vector<uint8_t> { };
    });
}

size_t CacheStorageDiskStore::computeRealBodySizeForStorage(const WebCore::DOMCacheEngine::ResponseBody& body)
{
    return encodeRecordBody(body).size();
}

static Vector<uint8_t> encodeRecord(const NetworkCache::Key& key, const Vector<uint8_t>& headerData, bool isBodyInline, const Vector<uint8_t>& bodyData, const SHA1::Digest& bodyHash, FileSystem::Salt salt)
{
    WTF::Persistence::Encoder encoder;
    encoder << currentVersion;
    encoder << key;
    encoder << WallTime { };
    encoder << computeSHA1(borrow(headerData)->span(), salt);
    encoder << (uint64_t)headerData.size();
    encoder << bodyHash;
    encoder << (uint64_t)bodyData.size();
    encoder << isBodyInline;
    encoder.encodeChecksum();

    auto metaData = encoder.span();
    Vector<uint8_t> result;
    result.append(metaData);
    result.appendVector(headerData);

    if (isBodyInline)
        result.appendVector(bodyData);

    return result;
}

void CacheStorageDiskStore::writeRecords(Vector<CacheStorageRecord>&& records, WriteRecordsCallback&& callback)
{
    Vector<RefPtr<StringImpl>> recordFiles;
    Vector<Vector<uint8_t>> recordDatas;
    Vector<Vector<uint8_t>> recordBlobDatas;
    for (auto&& record : borrow(records)) {
        recordFiles.append(recordFilePath(record.info.key()));
        auto bodyData = encodeRecordBody(record.responseBody);
        auto bodyHash = computeSHA1(borrow(bodyData)->span(), m_salt);
        bool shouldCreateBlob = shouldStoreBodyAsBlob(bodyData);
        auto recordInfoKey = record.info.key();
        auto headerData = encodeRecordHeader(WTF::move(record));
        auto recordData = encodeRecord(recordInfoKey, headerData, !shouldCreateBlob, bodyData, bodyHash, m_salt);
        recordDatas.append(WTF::move(recordData));
        if (!shouldCreateBlob)
            bodyData = { };
        recordBlobDatas.append(WTF::move(bodyData));
    }

    m_ioQueue->dispatch([this, protectedThis = Ref { *this }, recordFiles = crossThreadCopy(WTF::move(recordFiles)), recordDatas = crossThreadCopy(WTF::move(recordDatas)), recordBlobDatas = crossThreadCopy(WTF::move(recordBlobDatas)), callback = WTF::move(callback)]() mutable {
        bool result = true;
        // FIXME: we should probably stop writing and revert changes when result becomes false.
        for (size_t index = 0; index < recordFiles.size(); ++index) {
            auto recordFile = recordFiles[index];
            const auto recordData = borrow(recordDatas)[index];
            const auto recordBlobData = borrow(recordBlobDatas)[index];
            FileSystem::makeAllDirectories(FileSystem::parentPath(recordFile));
            if (!recordBlobData.isEmpty())  {
                if (!FileSystem::overwriteEntireFile(recordBlobFilePath(recordFile), recordBlobData)) {
                    result = false;
                    continue;
                }
            }
            if (!FileSystem::overwriteEntireFile(recordFile, recordData))
                result = false;
        }

        m_callbackQueue->dispatch([protectedThis = WTF::move(protectedThis), result, callback = WTF::move(callback)]() mutable {
            callback(WTF::move(result));
        });
    });
}

} // namespace WebKit
