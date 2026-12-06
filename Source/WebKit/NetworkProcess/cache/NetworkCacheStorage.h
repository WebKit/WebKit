/*
 * Copyright (C) 2014-2017 Apple Inc. All rights reserved.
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

#pragma once

#include "NetworkCacheBlobStorage.h"
#include "NetworkCacheData.h"
#include "NetworkCacheKey.h"
#include <WebCore/Timer.h>
#include <wtf/BloomFilter.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Deque.h>
#include <wtf/Function.h>
#include <wtf/HashCountedSet.h>
#include <wtf/HashSet.h>
#include <wtf/MonotonicTime.h>
#include <wtf/PriorityQueue.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WallTime.h>
#include <wtf/WorkQueue.h>
#include <wtf/text/WTFString.h>

namespace WebKit {
namespace NetworkCache {

class IOChannel;

class Storage : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<Storage, WTF::DestructionThread::MainRunLoop> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(Storage);
public:
    enum class Mode { Normal, AvoidRandomness };
    static RefPtr<Storage> open(StringImpl* cachePath, Mode, size_t capacity, size_t mainResourceBlobMemoryCacheFileLimit);

    enum class ReadOperationIdentifierType { };
    using ReadOperationIdentifier = ObjectIdentifier<ReadOperationIdentifierType>;
    enum class WriteOperationIdentifierType { };
    using WriteOperationIdentifier = ObjectIdentifier<WriteOperationIdentifierType>;

    struct Record {
        WTF_MAKE_STRUCT_TZONE_ALLOCATED(Record);

        Record() = default;
        Record(const Key& key, WallTime timeStamp, const Data& header, const Data& body, std::optional<SHA1::Digest> bodyHash)
            : key(key)
            , timeStamp(timeStamp)
            , header(header)
            , body(body)
            , bodyHash(bodyHash)
        {
        }
        Record isolatedCopy() const & { return { crossThreadCopy(key), timeStamp, header, body, bodyHash }; }
        Record isolatedCopy() && { return { crossThreadCopy(WTF::move(key)), timeStamp, WTF::move(header), WTF::move(body), WTF::move(bodyHash) }; }
        bool isNull() const { return key.isNull(); }

        Key key;
        WallTime timeStamp;
        Data header;
        Data body;
        std::optional<SHA1::Digest> bodyHash;
    };

    struct Timings {
        WTF_MAKE_STRUCT_TZONE_ALLOCATED(Timings);

        MonotonicTime startTime;
        MonotonicTime dispatchTime;
        MonotonicTime recordIOStartTime;
        MonotonicTime recordIOEndTime;
        MonotonicTime blobIOStartTime;
        MonotonicTime blobIOEndTime;
        MonotonicTime completionTime;
        size_t dispatchCountAtStart { 0 };
        size_t dispatchCountAtDispatch { 0 };
        bool synchronizationInProgressAtDispatch { false };
        bool shrinkInProgressAtDispatch { false };
        bool wasCanceled { false };
    };

    // This may call completion handler synchronously on failure.
    using RetrieveCompletionHandler = CompletionHandler<bool(Record&&, const Timings&)>;
    void retrieve(const Key&, unsigned priority, RetrieveCompletionHandler&&);
    NODELETE bool mayContain(const Key&) const;

    using MappedBodyHandler = Function<void (const Data& mappedBody)>;
    void store(const Record&, MappedBodyHandler&&, bool storeBlobInMemoryCache = false);

    void remove(const Key&);
    void remove(const Vector<Key>&, CompletionHandler<void()>&&);
    void clear(RefPtr<StringImpl>&& type, WallTime modifiedSinceTime, CompletionHandler<void()>&&);
    Vector<Key> pendingWriteKeys(StringImpl* type, const std::optional<RefPtr<StringImpl>>& partition) const;

    struct RecordInfo {
        size_t bodySize;
        double worth; // 0-1 where 1 is the most valuable.
        unsigned bodyShareCount;
        RefPtr<StringImpl> bodyHash;
        WallTime lastAccessTime;
    };
    enum class TraverseFlag : uint8_t {
        ComputeWorth = 1 << 0,
        ShareCount = 1 << 1,
        LastAccessedRecordPerPartition = 1 << 2,
    };
    using TraverseHandler = Function<void (const Record*, const RecordInfo&)>;
    // Null record signals end.
    void traverse(StringImpl* type, OptionSet<TraverseFlag>, TraverseHandler&&);
    void traverse(StringImpl* type, StringImpl* partition, OptionSet<TraverseFlag>, TraverseHandler&&);

    void setCapacity(size_t);
    size_t capacity() const { return m_capacity; }
    NODELETE size_t approximateSize() const;

    // Incrementing this number will delete all existing cache content for everyone. Do you really need to do it?
    static const unsigned version = 18;

    RefPtr<StringImpl> basePathIsolatedCopy() const;
    RefPtr<StringImpl> versionPath() const;
    RefPtr<StringImpl> recordsPathIsolatedCopy() const;

    const Salt& salt() const LIFETIME_BOUND { return m_salt; }

    ~Storage();

    void writeWithoutWaiting() { m_initialWriteDelay = 0_s; };

private:
    Storage(StringImpl* directoryPath, Mode, Salt, size_t capacity, size_t mainResourceBlobMemoryCacheFileLimit);

    RefPtr<StringImpl> recordDirectoryPathForKey(const Key&) const;
    RefPtr<StringImpl> recordPathForKey(const Key&) const;
    RefPtr<StringImpl> blobPathForKey(const Key&) const;

    void traverseInternal(StringImpl* partitionName, StringImpl* type, OptionSet<TraverseFlag>, TraverseHandler&&);

    void synchronize();
    void deleteOldVersions();
    void shrinkIfNeeded();
    void shrink();

    class ReadOperation;
    void dispatchReadOperation(std::unique_ptr<ReadOperation>);
    void dispatchPendingReadOperations();
    void finishReadOperation(Storage::ReadOperationIdentifier);
    void cancelAllReadOperations();

    class WriteOperation;
    void dispatchWriteOperation(std::unique_ptr<WriteOperation>);
    void dispatchPendingWriteOperations();
    void addWriteOperationActivity(WriteOperationIdentifier);
    bool removeWriteOperationActivity(WriteOperationIdentifier);
    void finishWriteOperationActivity(WriteOperationIdentifier);

    bool shouldStoreBodyAsBlob(const Data& bodyData);
    std::optional<BlobStorage::Blob> storeBodyAsBlob(WriteOperationIdentifier, const Storage::Record&, bool);
    Data encodeRecord(const Record&, std::optional<BlobStorage::Blob>);
    Record readRecord(const Data&);
    void readRecordFromData(Storage::ReadOperationIdentifier, MonotonicTime, std::optional<Vector<uint8_t>>&&);
    void readBlobIfNecessary(Storage::ReadOperationIdentifier, StringImpl* blobPath);

    void updateFileModificationTime(RefPtr<StringImpl>&& path);
    void removeFromPendingWriteOperations(const Key&);

    ConcurrentWorkQueue& ioQueue() LIFETIME_BOUND { return m_ioQueue.get(); }
    ConcurrentWorkQueue& backgroundIOQueue() LIFETIME_BOUND { return m_backgroundIOQueue.get(); }
    WorkQueue& serialBackgroundIOQueue() LIFETIME_BOUND { return m_serialBackgroundIOQueue.get(); }

    NODELETE bool mayContainBlob(const Key&) const;

    void addToRecordFilter(const Key&);
    void deleteFiles(const Key&);

    struct ReadOperationIsLowerPriority {
        NODELETE bool operator()(const std::unique_ptr<ReadOperation>&, const std::unique_ptr<ReadOperation>&) const;
    };

    size_t estimateRecordsSize(unsigned recordCount, unsigned blobCount) const;
    uint32_t volumeBlockSize() const;

    const RefPtr<StringImpl> m_basePath;
    const RefPtr<StringImpl> m_recordsPath;
    
    const Mode m_mode;
    const Salt m_salt;

    size_t m_capacity { std::numeric_limits<size_t>::max() };
    size_t m_approximateRecordsSize { 0 };
    mutable std::optional<uint32_t> m_volumeBlockSize;

    // 2^18 bit filter can support up to 26000 entries with false positive rate < 1%.
    using ContentsFilter = BloomFilter<18>;
    std::unique_ptr<ContentsFilter> m_recordFilter;
    std::unique_ptr<ContentsFilter> m_blobFilter;

    bool m_synchronizationInProgress { false };
    bool m_shrinkInProgress { false };
    size_t m_readOperationDispatchCount { 0 };

    Vector<Key::HashType> m_recordFilterHashesAddedDuringSynchronization;
    Vector<Key::HashType> m_blobFilterHashesAddedDuringSynchronization;

    PriorityQueue<std::unique_ptr<ReadOperation>, ReadOperationIsLowerPriority> m_pendingReadOperations;
    HashMap<ReadOperationIdentifier, std::unique_ptr<ReadOperation>> m_activeReadOperations;
    WebCore::Timer m_readOperationTimeoutTimer;

    Lock m_activitiesLock;
    HashCountedSet<WriteOperationIdentifier> m_writeOperationActivities WTF_GUARDED_BY_LOCK(m_activitiesLock);
    Deque<std::unique_ptr<WriteOperation>> m_pendingWriteOperations;
    HashMap<WriteOperationIdentifier, std::unique_ptr<WriteOperation>> m_activeWriteOperations;
    WebCore::Timer m_writeOperationDispatchTimer;

    const Ref<ConcurrentWorkQueue> m_ioQueue;
    const Ref<ConcurrentWorkQueue> m_backgroundIOQueue;
    const Ref<WorkQueue> m_serialBackgroundIOQueue;

    BlobStorage m_blobStorage;

    // By default, delay the start of writes a bit to avoid affecting early page load.
    // Completing writes will dispatch more writes without delay.
    Seconds m_initialWriteDelay { 1_s };
};

}
}
