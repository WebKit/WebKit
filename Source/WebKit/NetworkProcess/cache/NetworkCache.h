/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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

#include "NetworkCacheCompressionDictionaryEntry.h"
#include "NetworkCacheEntry.h"
#include "NetworkCacheStorage.h"
#include "PolicyDecision.h"
#include "WebPageProxyIdentifier.h"
#include "WebsiteData.h"
#include <WebCore/FrameIdentifier.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/ShareableResource.h>
#include <pal/SessionID.h>
#include <wtf/CompletionHandler.h>
#include <wtf/CrossThreadCopier.h>
#include <wtf/Hasher.h>
#include <wtf/Markable.h>
#include <wtf/OptionSet.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakHashSet.h>
#include <wtf/text/WTFString.h>

namespace WebCore {
class FragmentedSharedBuffer;
class LowPowerModeNotifier;
class ResourceRequest;
class SharedBuffer;
class ThermalMitigationNotifier;
class URLPattern;
enum class AdvancedPrivacyProtections : uint16_t;
enum class StoredCredentialsPolicy : uint8_t;
}

namespace WebKit {
namespace NetworkCache {

struct GlobalFrameID {
    WebPageProxyIdentifier webPageProxyID;
    WebCore::PageIdentifier webPageID;
    WebCore::FrameIdentifier frameID;

    static constexpr bool safeToCompareToHashTableEmptyOrDeletedValue = true;
};

inline void add(Hasher& hasher, const GlobalFrameID& identifier)
{
    add(hasher, identifier.webPageID, identifier.frameID);
}

inline bool operator==(const GlobalFrameID& a, const GlobalFrameID& b)
{
    // No need to check webPageProxyID since webPageIDs are globally unique and a given WebPage is always
    // associated with the same WebPageProxy.
    return a.webPageID == b.webPageID &&  a.frameID == b.frameID;
}

}
}

namespace WTF {

template<> struct HashTraits<WebKit::NetworkCache::GlobalFrameID> : GenericHashTraits<WebKit::NetworkCache::GlobalFrameID> {
    static WebKit::NetworkCache::GlobalFrameID emptyValue() { return { HashTraits<WebKit::WebPageProxyIdentifier>::emptyValue(), HashTraits<WebCore::PageIdentifier>::emptyValue(), HashTraits<WebCore::FrameIdentifier>::emptyValue() }; }
    static bool isEmptyValue(const WebKit::NetworkCache::GlobalFrameID& slot) { return slot.webPageID.isHashTableEmptyValue(); }

    static void constructDeletedValue(WebKit::NetworkCache::GlobalFrameID& slot) { new (NotNull, &slot.webPageID) WebCore::PageIdentifier(WTF::HashTableDeletedValue); }

    static bool isDeletedValue(const WebKit::NetworkCache::GlobalFrameID& slot) { return slot.webPageID.isHashTableDeletedValue(); }
};

}

namespace WebKit {

class NetworkProcess;

namespace NetworkCache {

class AsyncRevalidation;
class Cache;
class SpeculativeLoadManager;

struct MappedBody {
#if ENABLE(SHAREABLE_RESOURCE)
    RefPtr<WebCore::ShareableResource> shareableResource;
    std::optional<WebCore::ShareableResource::Handle> shareableResourceHandle;
#endif
};

enum class RetrieveDecision {
    Yes,
    NoDueToHTTPMethod,
    NoDueToConditionalRequest,
    NoDueToReloadIgnoringCache,
    NoDueToStreamingMedia
};

enum class SpeculativeLoadDecision {
    Yes,
    NoDueToVaryingHeaderMismatch,
    NoDueToCannotUse,
};

enum class StoreDecision {
    Yes,
    NoDueToProtocol,
    NoDueToHTTPMethod,
    NoDueToNoStoreResponse,
    NoDueToMissingExpirationHeaders,
    NoDueToNoStoreRequest,
    NoDueToUnlikelyToReuse,
    NoDueToStreamingMedia,
    NoDueToRequestContainingFragments,
    NoDueToHTTPStatusCode
};

enum class UseDecision {
    Use,
    Validate,
    AsyncRevalidate,
    NoDueToVaryingHeaderMismatch,
    NoDueToMissingValidatorFields,
    NoDueToDecodeFailure,
    NoDueToExpiredRedirect,
    NoDueToRequestContainingFragments
};

enum class CacheOption : uint8_t {
    // In testing mode we try to eliminate sources of randomness. Cache does not shrink and there are no read timeouts.
    TestingMode = 1 << 0,
    RegisterNotify = 1 << 1,
    SpeculativeRevalidation = 1 << 2,
};

enum class RecordType : uint8_t {
    Resource = 1 << 0,
    CompressionDictionary = 1 << 1,
};
const RefPtr<AtomStringImpl>& recordTypeName(RecordType);

class Cache : public RefCountedAndCanMakeWeakPtr<Cache> {
public:
    ~Cache();
    static RefPtr<Cache> open(StringImpl* cachePath, OptionSet<CacheOption>, PAL::SessionID);

    NODELETE size_t capacity() const;
    void updateCapacity();

    // Completion handler may get called back synchronously on failure.
    struct RetrieveInfo {
        WTF_MAKE_STRUCT_TZONE_ALLOCATED(RetrieveInfo);

        URL url;
        MonotonicTime startTime;
        MonotonicTime completionTime;
        unsigned priority;
        Storage::Timings storageTimings;
        Markable<RetrieveDecision> retrieveDecision;
        Markable<SpeculativeLoadDecision> speculativeLoadDecision;
        Markable<UseDecision> useDecision;

        RetrieveInfo isolatedCopy() && { return {
            crossThreadCopy(WTF::move(url)),
            startTime,
            completionTime,
            priority,
            storageTimings,
            retrieveDecision,
            speculativeLoadDecision,
            useDecision
        }; }

        RetrieveInfo isolatedCopy() const & { return {
            crossThreadCopy(url),
            startTime,
            completionTime,
            priority,
            storageTimings,
            retrieveDecision,
            speculativeLoadDecision,
            useDecision
        }; }
    };
    using RetrieveCompletionHandler = Function<void(std::unique_ptr<Entry>, const RetrieveInfo&)>;
    void retrieve(const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy, std::optional<GlobalFrameID>, std::optional<NavigatingToAppBoundDomain>, bool allowPrivacyProxy, OptionSet<WebCore::AdvancedPrivacyProtections>, RetrieveCompletionHandler&&);
    std::unique_ptr<Entry> store(const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy, const WebCore::ResourceResponse&, PrivateRelayed, RefPtr<WebCore::FragmentedSharedBuffer>&&, Function<void(MappedBody&&)>&& = nullptr);
    std::unique_ptr<Entry> storeRedirect(const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy, const WebCore::ResourceResponse&, const WebCore::ResourceRequest& redirectRequest, std::optional<Seconds> maxAgeCap);
    void storeCompressionDictionary(const WebCore::ResourceRequest&, const WebCore::ResourceResponse&, RefPtr<WebCore::FragmentedSharedBuffer>&&, CompressionDictionaryEntry::Info&&);

    using CompressionDictionaryHash = std::array<uint8_t, CompressionDictionaryEntry::hashSize>;
    struct CompressionDictionaryMatch {
        Key key;
        CompressionDictionaryHash hash;
        RefPtr<StringImpl> id;
    };
    std::optional<CompressionDictionaryMatch> bestCompressionDictionaryMatch(const WebCore::ResourceRequest&, WebCore::FetchOptions::Destination);
    Vector<Key> compressionDictionaryKeys(StringImpl* partition) const;
    Vector<Key> pendingKeys(OptionSet<RecordType>, const std::optional<RefPtr<StringImpl>>& partition = std::nullopt) const;
    void retrieveCompressionDictionary(const Key&, const CompressionDictionaryHash&, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);

    std::unique_ptr<Entry> update(const WebCore::ResourceRequest&, const Entry&, const WebCore::ResourceResponse& validatingResponse, PrivateRelayed);

    struct WTF_VIEW_TYPE TraversalRecord {
        const Storage::Record& record;
        const Storage::RecordInfo& recordInfo;
        std::optional<RecordType> type() const;
        std::optional<URL> url() const;
    };
    void traverseRecords(Function<void(const TraversalRecord*)>&&);
    void traverseRecords(StringImpl* partition, Function<void(const TraversalRecord*)>&&);
    void traverseCompressionDictionaryRecords(StringImpl* partition, Function<void(const TraversalRecord*)>&&);

    void remove(const Key&);
    void remove(const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy);
    void remove(const Vector<Key>&, Function<void()>&&, WallTime dictionariesRegisteredNotAfter = WallTime::infinity());

    void clear();
    void clear(WallTime modifiedSince, Function<void()>&&);

    std::unique_ptr<Entry> makeEntry(const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy, const WebCore::ResourceResponse&, PrivateRelayed, RefPtr<WebCore::FragmentedSharedBuffer>&&);
    std::unique_ptr<Entry> makeRedirectEntry(const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy, const WebCore::ResourceResponse&, const WebCore::ResourceRequest& redirectRequest);

    void dumpContentsToFile();

    RefPtr<StringImpl> recordsPathIsolatedCopy() const;

    SpeculativeLoadManager* speculativeLoadManager() LIFETIME_BOUND { return m_speculativeLoadManager.get(); }

    void startAsyncRevalidationIfNeeded(const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy, const NetworkCache::Key&, std::unique_ptr<Entry>&&, const GlobalFrameID&, std::optional<NavigatingToAppBoundDomain>, bool allowPrivacyProxy, OptionSet<WebCore::AdvancedPrivacyProtections>);

    void browsingContextRemoved(WebPageProxyIdentifier, WebCore::PageIdentifier, WebCore::FrameIdentifier);

    PAL::SessionID sessionID() const { return m_sessionID; }
    const RefPtr<StringImpl>& storageDirectory() const LIFETIME_BOUND { return m_storageDirectory; }
    void fetchData(bool shouldComputeSize, CompletionHandler<void(Vector<WebsiteData::Entry>&&)>&&);
    void fetchOriginAccessTimes(CompletionHandler<void(HashMap<WebCore::RegistrableDomain, WallTime>&&)>&&);
    void deleteData(const Vector<WebCore::SecurityOriginData>&, CompletionHandler<void()>&&);
    void deleteDataForRegistrableDomains(const Vector<WebCore::RegistrableDomain>&, CompletionHandler<void(HashSet<WebCore::RegistrableDomain>&&)>&&);

private:
    Cache(StringImpl* storageDirectory, Ref<Storage>&&, OptionSet<CacheOption>, PAL::SessionID);

    Key makeCacheKey(RecordType, const WebCore::ResourceRequest&, WebCore::StoredCredentialsPolicy);

    void traverseRecordsOfTypes(OptionSet<RecordType>, const std::optional<RefPtr<StringImpl>>& partition, OptionSet<Storage::TraverseFlag>, Function<void(const TraversalRecord*)>&&);

    static void completeRetrieve(RetrieveCompletionHandler&&, std::unique_ptr<Entry>, RetrieveInfo&);

    RefPtr<StringImpl> dumpFilePath() const;
    void deleteDumpFile();

    std::optional<Seconds> maxAgeCap(Entry&, const WebCore::ResourceRequest&, PAL::SessionID);

    const Ref<Storage> m_storage;

    bool shouldUseSpeculativeLoadManager() const;
    void updateSpeculativeLoadManagerEnabledState();

    const std::unique_ptr<WebCore::LowPowerModeNotifier> m_lowPowerModeNotifier;
    const RefPtr<WebCore::ThermalMitigationNotifier> m_thermalMitigationNotifier;
    std::unique_ptr<SpeculativeLoadManager> m_speculativeLoadManager;

    HashMap<Key, Ref<AsyncRevalidation>> m_pendingAsyncRevalidations;
    HashMap<GlobalFrameID, WeakHashSet<AsyncRevalidation>> m_pendingAsyncRevalidationByPage;

    unsigned m_traverseCount { 0 };

    // A storage shrink does not report evictions, so an entry can outlive its record.
    struct CompressionDictionaryIndexEntry {
        CompressionDictionaryMatch match;
        RefPtr<WebCore::URLPattern> pattern;
        CompressionDictionaryEntry::DestinationSet matchDest;
        unsigned matchLength { 0 };
        WallTime expirationTime;
        WallTime timeStamp;
    };
    static bool isBetterCompressionDictionaryMatch(const CompressionDictionaryIndexEntry& candidate, const CompressionDictionaryIndexEntry& best);
    void populateCompressionDictionaryIndex();
    void addToCompressionDictionaryIndex(const CompressionDictionaryEntry&);
    // Returns false, keeping the entry, if it was registered after registeredNotAfter.
    bool removeFromCompressionDictionaryIndex(const Key&, WallTime registeredNotAfter = WallTime::infinity());

    HashMap<RefPtr<StringImpl>, Vector<CompressionDictionaryIndexEntry>> m_compressionDictionaryIndex;
    // What changed while the startup scan ran, so records it delivers late can be skipped.
    struct CompressionDictionaryIndexPopulation {
        CompressionDictionaryIndexPopulation()
            : clearedSince(WallTime::infinity())
        {
        }
        HashMap<Key, WallTime> removedKeys;
        WallTime clearedSince;
    };
    std::optional<CompressionDictionaryIndexPopulation> m_compressionDictionaryIndexPopulation;
    PAL::SessionID m_sessionID;
    RefPtr<StringImpl> m_storageDirectory;
};

} // namespace NetworkCache
} // namespace WebKit
