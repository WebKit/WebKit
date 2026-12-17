/*
 * Copyright (C) 2015-2022 Apple Inc. All rights reserved.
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
#include "APIContentRuleListStore.h"

#include <wtf/text/TextStream.h>

#if ENABLE(CONTENT_EXTENSIONS)

#include "APIContentRuleList.h"
#include "Logging.h"
#include "NetworkCacheData.h"
#include "NetworkCacheFileSystem.h"
#include "WebCompiledContentRuleList.h"
#include <WebCore/ContentExtensionCompiler.h>
#include <WebCore/ContentExtensionError.h>
#include <WebCore/ContentExtensionParser.h>
#include <WebCore/DFABytecodeInterpreter.h>
#include <WebCore/QualifiedName.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/SharedMemory.h>
#include <string>
#include <wtf/CompletionHandler.h>
#include <wtf/CrossThreadCopier.h>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/HashMap.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RunLoop.h>
#include <wtf/StdLibExtras.h>
#include <wtf/WeakRandom.h>
#include <wtf/WorkQueue.h>
#include <wtf/persistence/PersistentDecoder.h>
#include <wtf/persistence/PersistentEncoder.h>
#include <wtf/text/MakeString.h>

namespace API {
using namespace WebKit::NetworkCache;
using namespace FileSystem;

static HashMap<WTF::String, std::pair<Ref<WorkQueue>, unsigned>>& workQueueMap()
{
    static MainRunLoopNeverDestroyed<HashMap<WTF::String, std::pair<Ref<WorkQueue>, unsigned>>> map;
    return map.get();
}

static WorkQueue& retainWorkQueueForPath(const WTF::String& path)
{
    auto& map = workQueueMap();
    auto result = map.ensure(path, [] {
        return std::pair { WorkQueue::create("ContentRuleListStore Queue"_s), 0u };
    });
    ++result.iterator->value.second;
    return result.iterator->value.first.get();
}

static void releaseWorkQueueForPath(const WTF::String& path)
{
    auto& map = workQueueMap();
    auto it = map.find(path);
    RELEASE_ASSERT(it != map.end());
    if (!--it->value.second)
        map.remove(it);
}

static WTF::String resolvedStorePath(const WTF::String& storePath)
{
    makeAllDirectories(storePath.impl());
    return realPath(storePath.impl());
}

ContentRuleListStore& ContentRuleListStore::defaultStoreSingleton()
{
    static NeverDestroyed<Ref<ContentRuleListStore>> defaultStore = adoptRef(*new ContentRuleListStore);
    return defaultStore->get();
}

Ref<ContentRuleListStore> ContentRuleListStore::storeWithPath(const WTF::String& storePath)
{
    return adoptRef(*new ContentRuleListStore(storePath));
}

ContentRuleListStore::ContentRuleListStore()
    : ContentRuleListStore(defaultStorePath())
{
}

ContentRuleListStore::ContentRuleListStore(const WTF::String& storePath)
    : m_storePath(resolvedStorePath(storePath))
    , m_workQueue(retainWorkQueueForPath(m_storePath))
{
}

ContentRuleListStore::~ContentRuleListStore()
{
    releaseWorkQueueForPath(m_storePath);
}

static constexpr auto constructedPathPrefix { "ContentRuleList-"_s };

static WTF::String constructedPath(const WTF::String& base, const WTF::String& identifier)
{
    RELEASE_ASSERT(!base.isEmpty());
    return pathByAppendingComponent(base, makeString(constructedPathPrefix, encodeForFileName(identifier.impl())));
}

// The size and offset of the densely packed bytes in the file, not sizeof and offsetof, which would
// represent the size and offset of the structure in memory, possibly with compiler-added padding.
constexpr size_t currentVersionFileHeaderSize = 2 * sizeof(uint32_t) + 7 * sizeof(uint64_t);

NODELETE static constexpr size_t headerSize(uint32_t version)
{
    if (version < 12)
        return 2 * sizeof(uint32_t) + 5 * sizeof(uint64_t);
    return currentVersionFileHeaderSize;
}

struct ContentRuleListMetaData {
    uint32_t version { ContentRuleListStore::CurrentContentRuleListFileVersion };
    uint64_t sourceSize { 0 };
    uint64_t actionsSize { 0 };
    uint64_t urlFiltersBytecodeSize { 0 };
    uint64_t topURLFiltersBytecodeSize { 0 };
    uint64_t frameURLFiltersBytecodeSize { 0 };
    uint32_t unused32bits { false };
    uint64_t unused64bits1 { 0 };
    uint64_t unused64bits2 { 0 }; // Additional space on disk reserved so we can add something without incrementing the version number.

    NODELETE size_t fileSize() const
    {
        return headerSize(version)
            + sourceSize
            + actionsSize
            + urlFiltersBytecodeSize
            + topURLFiltersBytecodeSize
            + frameURLFiltersBytecodeSize;
    }
};

static WebKit::NetworkCache::Data encodeContentRuleListMetaData(const ContentRuleListMetaData& metaData)
{
    WTF::Persistence::Encoder encoder;

    encoder << metaData.version;
    encoder << metaData.sourceSize;
    encoder << metaData.actionsSize;
    encoder << metaData.urlFiltersBytecodeSize;
    encoder << metaData.topURLFiltersBytecodeSize;
    encoder << metaData.frameURLFiltersBytecodeSize;
    encoder << metaData.unused32bits;
    encoder << metaData.unused64bits1;
    encoder << metaData.unused64bits2;

    ASSERT(encoder.bufferSize() == currentVersionFileHeaderSize);
    return WebKit::NetworkCache::Data(encoder.span());
}

template<typename T> void getData(const T&, NOESCAPE const Function<bool(std::span<const uint8_t>)>&);
template<> void getData(const WebKit::NetworkCache::Data& data, NOESCAPE const Function<bool(std::span<const uint8_t>)>& function)
{
    data.apply(function);
}
template<> void getData(const WebCore::SharedBuffer& data, NOESCAPE const Function<bool(std::span<const uint8_t>)>& function)
{
    function(data.span());
}

static std::optional<ContentRuleListMetaData> decodeContentRuleListMetaData(const WebKit::NetworkCache::Data& fileData)
{
    ContentRuleListMetaData metaData;
    auto span = fileData.span();

    WTF::Persistence::Decoder decoder(span);
    
    std::optional<uint32_t> version;
    decoder >> version;
    if (!version)
        return std::nullopt;
    metaData.version = WTF::move(*version);

    std::optional<uint64_t> sourceSize;
    decoder >> sourceSize;
    if (!sourceSize)
        return std::nullopt;
    metaData.sourceSize = WTF::move(*sourceSize);

    std::optional<uint64_t> actionsSize;
    decoder >> actionsSize;
    if (!actionsSize)
        return std::nullopt;
    metaData.actionsSize = WTF::move(*actionsSize);

    std::optional<uint64_t> urlFiltersBytecodeSize;
    decoder >> urlFiltersBytecodeSize;
    if (!urlFiltersBytecodeSize)
        return std::nullopt;
    metaData.urlFiltersBytecodeSize = WTF::move(*urlFiltersBytecodeSize);

    std::optional<uint64_t> topURLFiltersBytecodeSize;
    decoder >> topURLFiltersBytecodeSize;
    if (!topURLFiltersBytecodeSize)
        return std::nullopt;
    metaData.topURLFiltersBytecodeSize = WTF::move(*topURLFiltersBytecodeSize);

    std::optional<uint64_t> frameURLFiltersBytecodeSize;
    decoder >> frameURLFiltersBytecodeSize;
    if (!frameURLFiltersBytecodeSize)
        return std::nullopt;
    metaData.frameURLFiltersBytecodeSize = WTF::move(*frameURLFiltersBytecodeSize);

    std::optional<uint32_t> unused32bits;
    decoder >> unused32bits;
    if (!unused32bits)
        return std::nullopt;
    metaData.unused32bits = 0;

    if (metaData.version < 12)
        return metaData;

    std::optional<uint64_t> unused1;
    decoder >> unused1;
    if (!unused1)
        return std::nullopt;
    metaData.unused64bits1 = 0;

    std::optional<uint64_t> unused2;
    decoder >> unused2;
    if (!unused2)
        return std::nullopt;
    metaData.unused64bits2 = 0;

    return metaData;
}

struct MappedData {
    ContentRuleListMetaData metaData;
    WebKit::NetworkCache::Data data;
};

static bool validateContentRuleListActionsMatchingEverything(const WTF::String& path, const WebKit::NetworkCache::Data& fileData, const ContentRuleListMetaData& metaData)
{
    const size_t headerAndSourceSize = headerSize(metaData.version) + metaData.sourceSize;
    const size_t actionsOffset = headerAndSourceSize;
    const size_t urlFiltersOffset = actionsOffset + metaData.actionsSize;
    if (!metaData.urlFiltersBytecodeSize)
        return true;
    if (urlFiltersOffset + metaData.urlFiltersBytecodeSize > fileData.size())
        return false;

    WebCore::ContentExtensions::DFABytecodeInterpreter interpreter(fileData.span().subspan(urlFiltersOffset, metaData.urlFiltersBytecodeSize));
    auto universalActions = copyToVector(interpreter.actionsMatchingEverything());
    for (uint64_t universalActionLocation : universalActions) {
        if (universalActionLocation >= metaData.actionsSize) {
            LOG_WITH_STREAM(ContentRuleLists, stream << "Universal action has location outside range of serialized actions. The compiled extension may be corrupted: "_s << path);
            return false;
        }
    }
    return true;
}

static std::optional<MappedData> openAndMapContentRuleList(const WTF::String& path)
{
    if (!FileSystem::makeSafeToUseMemoryMapForPath(path.impl()))
        return std::nullopt;
    auto fileData = mapFile(path);
    if (fileData.isNull())
        return std::nullopt;
    auto metaData = decodeContentRuleListMetaData(fileData);
    if (!metaData)
        return std::nullopt;

    return {{ WTF::move(*metaData), { WTF::move(fileData) }}};
}

static bool writeDataToFile(const WebKit::NetworkCache::Data& fileData, FileHandle& fileHandle)
{
    bool success = true;
    fileData.apply([&fileHandle, &success](std::span<const uint8_t> span) {
        if (!fileHandle.write(span)) {
            success = false;
            return false;
        }
        return true;
    });
    
    return success;
}

class CompilationProgress final : public ThreadSafeRefCounted<CompilationProgress, WTF::DestructionThread::MainRunLoop> {
public:
    static Ref<CompilationProgress> create(ContentRuleListStore::ProgressHandler&& handler)
    {
        return adoptRef(*new CompilationProgress(WTF::move(handler)));
    }

    void report(size_t processedPatternCount, size_t patternCount)
    {
        RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, processedPatternCount, patternCount] {
            protectedThis->m_handler(processedPatternCount, patternCount);
        });
    }

private:
    explicit CompilationProgress(ContentRuleListStore::ProgressHandler&& handler)
        : m_handler(WTF::move(handler))
    {
    }

    ContentRuleListStore::ProgressHandler m_handler;
};

static std::expected<MappedData, std::error_code> compiledToFile(WTF::String&& json, Vector<WebCore::ContentExtensions::ContentExtensionRule>&& parsedRules, const WTF::String& finalFilePath, RefPtr<CompilationProgress>&& progress)
{
    using namespace WebCore::ContentExtensions;

    class CompilationClient final : public ContentExtensionCompilationClient {
    public:
        CompilationClient(FileSystem::FileHandle&& fileHandle, ContentRuleListMetaData& metaData, RefPtr<CompilationProgress>&& progress)
            : m_fileHandle(WTF::move(fileHandle))
            , m_metaData(metaData)
            , m_progress(WTF::move(progress))
        {
            ASSERT(!metaData.sourceSize);
            ASSERT(!metaData.actionsSize);
            ASSERT(!metaData.urlFiltersBytecodeSize);
            ASSERT(!metaData.topURLFiltersBytecodeSize);
            ASSERT(!metaData.frameURLFiltersBytecodeSize);
        }

        void writeSource(WTF::String&& sourceJSON) final
        {
            ASSERT(!m_sourceWritten);
            ASSERT(!m_actionsWritten);
            ASSERT(!m_urlFiltersBytecodeWritten);
            ASSERT(!m_topURLFiltersBytecodeWritten);
            ASSERT(!m_frameURLFiltersBytecodeWritten);

            writeToFile(sourceJSON.is8Bit());
            m_sourceWritten += sizeof(bool);
            if (sourceJSON.is8Bit()) {
                writeToFile(WebKit::NetworkCache::Data(sourceJSON.span8()));
                m_sourceWritten += sourceJSON.length();
            } else {
                writeToFile(WebKit::NetworkCache::Data(asBytes(sourceJSON.span16())));
                m_sourceWritten += sourceJSON.length() * sizeof(char16_t);
            }
        }

        void writeActions(Vector<SerializedActionByte>&& actions) final
        {
            ASSERT(!m_actionsWritten);
            ASSERT(!m_urlFiltersBytecodeWritten);
            ASSERT(!m_topURLFiltersBytecodeWritten);
            ASSERT(!m_frameURLFiltersBytecodeWritten);
            m_actionsWritten += actions.size();
            writeToFile(WebKit::NetworkCache::Data(WTF::move(actions)));
        }

        void writeURLFiltersBytecode(Vector<DFABytecode>&& bytecode) final
        {
            ASSERT(!m_topURLFiltersBytecodeWritten);
            ASSERT(!m_frameURLFiltersBytecodeWritten);
            m_urlFiltersBytecodeWritten += bytecode.size();
            writeToFile(WebKit::NetworkCache::Data(WTF::move(bytecode)));
        }

        void writeTopURLFiltersBytecode(Vector<DFABytecode>&& bytecode) final
        {
            ASSERT(!m_frameURLFiltersBytecodeWritten);
            m_topURLFiltersBytecodeWritten += bytecode.size();
            writeToFile(WebKit::NetworkCache::Data(WTF::move(bytecode)));
        }

        void writeFrameURLFiltersBytecode(Vector<DFABytecode>&& bytecode) final
        {
            m_frameURLFiltersBytecodeWritten += bytecode.size();
            writeToFile(WebKit::NetworkCache::Data(WTF::move(bytecode)));
        }

        void reportProgress(size_t processedPatternCount, size_t patternCount) final
        {
            if (m_progress)
                m_progress->report(processedPatternCount, patternCount);
        }

        void finalize() final
        {
            m_metaData.sourceSize = m_sourceWritten;
            m_metaData.actionsSize = m_actionsWritten;
            m_metaData.urlFiltersBytecodeSize = m_urlFiltersBytecodeWritten;
            m_metaData.topURLFiltersBytecodeSize = m_topURLFiltersBytecodeWritten;
            m_metaData.frameURLFiltersBytecodeSize = m_frameURLFiltersBytecodeWritten;

            WebKit::NetworkCache::Data header = encodeContentRuleListMetaData(m_metaData);
            if (!m_hadFileError && !m_fileHandle.seek(0ll, FileSeekOrigin::Beginning)) {
                RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: seek to file beginning failed");
                m_fileHandle = { };
                m_hadFileError = true;
                return;
            }

            writeToFile(header);

            // Close file to flush changes to disk.
            m_fileHandle = { };
        }

        NODELETE bool hadErrorWhileWritingToFile() { return m_hadFileError; }

    private:
        void writeToFile(bool value)
        {
            writeToFile(WebKit::NetworkCache::Data(asByteSpan(value)));
        }

        void writeToFile(const WebKit::NetworkCache::Data& data)
        {
            if (!m_hadFileError && !writeDataToFile(data, m_fileHandle)) {
                RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: writeDataToFile failed");
                m_fileHandle = { };
                m_hadFileError = true;
            }
        }

        FileSystem::FileHandle m_fileHandle;
        ContentRuleListMetaData& m_metaData;
        const RefPtr<CompilationProgress> m_progress;
        size_t m_sourceWritten { 0 };
        size_t m_actionsWritten { 0 };
        size_t m_urlFiltersBytecodeWritten { 0 };
        size_t m_topURLFiltersBytecodeWritten { 0 };
        size_t m_frameURLFiltersBytecodeWritten { 0 };
        bool m_hadFileError { false };
    };

    auto [temporaryFilePath, temporaryFileHandle] = openTemporaryFile("ContentRuleList"_s, { }, parentPath(finalFilePath.impl()));
    if (!temporaryFileHandle) {
        RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: Opening temporary file failed.");
        return makeUnexpected(ContentRuleListStore::Error::CompileFailed);
    }

    std::array<uint8_t, currentVersionFileHeaderSize> invalidHeader;
    invalidHeader.fill(0xFF);

    // This header will be rewritten in CompilationClient::finalize.
    if (!temporaryFileHandle.write(invalidHeader)) {
        RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: Writing header to file failed.");
        return makeUnexpected(ContentRuleListStore::Error::CompileFailed);
    }

    ContentRuleListMetaData metaData;
    CompilationClient compilationClient(WTF::move(temporaryFileHandle), metaData, WTF::move(progress));
    
    if (auto compilerError = compileRuleList(compilationClient, WTF::move(json), WTF::move(parsedRules))) {
        RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: Compiling failed.");
        return makeUnexpected(compilerError);
    }

    if (compilationClient.hadErrorWhileWritingToFile()) {
        RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: Writing to file failed.");
        return makeUnexpected(ContentRuleListStore::Error::CompileFailed);
    }

    // Try and delete any files at the destination instead of overwriting them
    // in case there is already a file there and it is mmapped.
    deleteFile(finalFilePath.impl());

    if (!moveFile(temporaryFilePath, finalFilePath.impl())) {
        RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: Moving file failed.");
        return makeUnexpected(ContentRuleListStore::Error::CompileFailed);
    }

    if (!FileSystem::makeSafeToUseMemoryMapForPath(finalFilePath.impl())) {
        RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: makeSafeToUseMemoryMapForPath failed.");
        return makeUnexpected(ContentRuleListStore::Error::CompileFailed);
    }

    auto mappedData = mapFile(finalFilePath);
    if (mappedData.isNull()) {
        RELEASE_LOG_ERROR(ContentRuleLists, "Content Rule List compiling failed: Mapping file failed.");
        return makeUnexpected(ContentRuleListStore::Error::CompileFailed);
    }

    return {{ WTF::move(metaData), WTF::move(mappedData) }};
}

static Ref<API::ContentRuleList> createExtension(WTF::String&& identifier, MappedData&& data)
{
    auto sharedMemory = data.data.tryCreateSharedMemory();

    // Content extensions are always compiled to files, and at this point the file
    // has been already mapped, therefore tryCreateSharedMemory() cannot fail.
    RELEASE_ASSERT(sharedMemory);

    const size_t headerAndSourceSize = headerSize(data.metaData.version) + data.metaData.sourceSize;
    const size_t actionsOffset = headerAndSourceSize;
    const size_t urlFiltersOffset = actionsOffset + data.metaData.actionsSize;
    const size_t topURLFiltersOffset = urlFiltersOffset + data.metaData.urlFiltersBytecodeSize;
    const size_t frameURLFiltersOffset = topURLFiltersOffset + data.metaData.topURLFiltersBytecodeSize;

    auto compiledContentRuleListData = WebKit::WebCompiledContentRuleListData(
        WTF::move(identifier),
        sharedMemory.releaseNonNull(),
        actionsOffset,
        data.metaData.actionsSize,
        urlFiltersOffset,
        data.metaData.urlFiltersBytecodeSize,
        topURLFiltersOffset,
        data.metaData.topURLFiltersBytecodeSize,
        frameURLFiltersOffset,
        data.metaData.frameURLFiltersBytecodeSize
    );

    RefPtr compiledContentRuleList = WebKit::WebCompiledContentRuleList::create(WTF::move(compiledContentRuleListData));
    ASSERT(compiledContentRuleList);
    return API::ContentRuleList::create(compiledContentRuleList.releaseNonNull(), WTF::move(data.data));
}

static WTF::String getContentRuleListSourceFromMappedFile(const MappedData& mappedData)
{
    ASSERT(!RunLoop::isMain());

    if (mappedData.metaData.version == std::numeric_limits<decltype(mappedData.metaData.version)>::max()) {
        WTFLogAlways("Content Rule List source recovery failed: Version is invalid.");
        return { };
    }

    if (mappedData.metaData.version < 9) {
        WTFLogAlways("Content Rule List source recovery failed: Version is too old to recover the original JSON source from disk.");
        return { };
    }

    auto sourceSizeBytes = mappedData.metaData.sourceSize;
    if (!sourceSizeBytes || sourceSizeBytes == std::numeric_limits<decltype(sourceSizeBytes)>::max()) {
        WTFLogAlways("Content Rule List source recovery failed: No source size specified; cannot retrieve content.");
        return { };
    }

    auto headerSizeBytes = headerSize(mappedData.metaData.version);
    if (headerSizeBytes > std::numeric_limits<decltype(headerSizeBytes)>::max() - sourceSizeBytes) {
        WTFLogAlways("Content Rule List source recovery failed: Source size is invalid and would overflow.");
        return { };
    }

    auto dataSpan = mappedData.data.span();
    if (dataSpan.size() < headerSizeBytes + sourceSizeBytes) {
        WTFLogAlways("Content Rule List source recovery failed: Data size is smaller than the header and source size; data is invalid.");
        return { };
    }

    bool is8Bit = dataSpan[headerSizeBytes];
    size_t start = headerSizeBytes + sizeof(bool);
    size_t length = sourceSizeBytes - sizeof(bool);

    if (is8Bit)
        return byteCast<Latin1Character>(dataSpan.subspan(start, length));

    if (length % sizeof(char16_t)) {
        ASSERT_NOT_REACHED();
        WTFLogAlways("Content Rule List source recovery failed: Length is not a multiple of char16_t size; data is corrupted.");
        return { };
    }

    return spanReinterpretCast<const char16_t>(dataSpan.subspan(start, length));
}

void ContentRuleListStore::lookupContentRuleList(WTF::String&& identifier, CompletionHandler<void(RefPtr<API::ContentRuleList>, std::error_code)> completionHandler)
{
    auto filePath = constructedPath(m_storePath, identifier);
    lookupContentRuleListFile(WTF::move(filePath), WTF::move(identifier), WTF::move(completionHandler));
}

void ContentRuleListStore::lookupContentRuleListFile(WTF::String&& filePath, WTF::String&& identifier, CompletionHandler<void(RefPtr<API::ContentRuleList>, std::error_code)> completionHandler)
{
    ASSERT(RunLoop::isMain());

    m_workQueue->dispatch([protectedThis = Ref { *this }, filePath = WTF::move(filePath).isolatedCopy(), identifier = WTF::move(identifier).isolatedCopy(), completionHandler = WTF::move(completionHandler)]() mutable {
        auto contentRuleList = openAndMapContentRuleList(filePath);
        if (!contentRuleList) {
            RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), completionHandler = WTF::move(completionHandler)] () mutable {
                completionHandler(nullptr, Error::LookupFailed);
            });
            return;
        }

        bool versionMismatch = contentRuleList->metaData.version != ContentRuleListStore::CurrentContentRuleListFileVersion;
        bool fileSizeMismatch = contentRuleList->metaData.fileSize() != contentRuleList->data.size();
        bool actionsMatchingEverythingValid = validateContentRuleListActionsMatchingEverything(identifier, contentRuleList->data,  contentRuleList->metaData);

        if (versionMismatch || fileSizeMismatch || !actionsMatchingEverythingValid) {
            if (auto sourceFromOldVersion = getContentRuleListSourceFromMappedFile(*contentRuleList); actionsMatchingEverythingValid && !sourceFromOldVersion.isEmpty()) {
                RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), sourceFromOldVersion = WTF::move(sourceFromOldVersion).isolatedCopy(), identifier = WTF::move(identifier).isolatedCopy(), completionHandler = WTF::move(completionHandler)] () mutable {
                    protectedThis->compileContentRuleList(WTF::move(identifier), WTF::move(sourceFromOldVersion), WTF::move(completionHandler));
                });
                return;
            }

            RunLoop::mainSingleton().dispatch([versionMismatch, protectedThis = WTF::move(protectedThis), completionHandler = WTF::move(completionHandler)] () mutable {
                completionHandler(nullptr, versionMismatch ? Error::VersionMismatch : (Error::LookupFailed));
            });
            return;
        }

        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), identifier = WTF::move(identifier).isolatedCopy(), contentRuleList = WTF::move(*contentRuleList), completionHandler = WTF::move(completionHandler)] () mutable {
            completionHandler(createExtension(WTF::move(identifier), WTF::move(contentRuleList)), { });
        });
    });
}

void ContentRuleListStore::getAvailableContentRuleListIdentifiers(CompletionHandler<void(WTF::Vector<WTF::String>&&)> completionHandler)
{
    ASSERT(RunLoop::isMain());

    m_workQueue->dispatch([protectedThis = Ref { *this }, storePath = m_storePath.isolatedCopy(), completionHandler = WTF::move(completionHandler)]() mutable {
        Vector<WTF::String> identifiers;
        for (auto& fileName : listDirectory(storePath.impl())) {
            if (startsWith(fileName, constructedPathPrefix))
                identifiers.append(decodeFromFilename(substring(fileName, constructedPathPrefix.length()).get()));
        }

        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), completionHandler = WTF::move(completionHandler), identifiers = WTF::move(identifiers)]() mutable {
            completionHandler(WTF::move(identifiers));
        });
    });
}

void ContentRuleListStore::compileContentRuleList(WTF::String&& identifier, WTF::String&& json, CompletionHandler<void(RefPtr<API::ContentRuleList>, std::error_code)> completionHandler)
{
    compileContentRuleList(WTF::move(identifier), WTF::move(json), nullptr, WTF::move(completionHandler));
}

void ContentRuleListStore::compileContentRuleList(WTF::String&& identifier, WTF::String&& json, ProgressHandler&& progressHandler, CompletionHandler<void(RefPtr<API::ContentRuleList>, std::error_code)> completionHandler)
{
    auto filePath = constructedPath(m_storePath, identifier);
    compileContentRuleListFile(WTF::move(filePath), WTF::move(identifier), WTF::move(json), WebCore::ContentExtensions::CSSSelectorsAllowed::Yes, WTF::move(progressHandler), WTF::move(completionHandler));
}

void ContentRuleListStore::compileContentRuleListFile(WTF::String&& filePath, WTF::String&& identifier, WTF::String&& json, WebCore::ContentExtensions::CSSSelectorsAllowed cssSelectorsAllowed, ProgressHandler&& progressHandler, CompletionHandler<void(RefPtr<API::ContentRuleList>, std::error_code)> completionHandler)
{
    ASSERT(RunLoop::isMain());

    WebCore::QualifiedName::init();

    std::expected<Vector<WebCore::ContentExtensions::ContentExtensionRule>, std::error_code> parsedRules;
    if (cssSelectorsAllowed == WebCore::ContentExtensions::CSSSelectorsAllowed::Yes) {
        parsedRules = WebCore::ContentExtensions::parseRuleList(json, cssSelectorsAllowed);
        if (!parsedRules.has_value())
            return completionHandler(nullptr, parsedRules.error());
    }

    RefPtr<CompilationProgress> progress;
    if (progressHandler)
        progress = CompilationProgress::create(WTF::move(progressHandler));

    m_workQueue->dispatch([protectedThis = Ref { *this }, filePath = WTF::move(filePath).isolatedCopy(), identifier = WTF::move(identifier).isolatedCopy(), json = WTF::move(json).isolatedCopy(), parsedRules = crossThreadCopy(WTF::move(parsedRules).value()), storePath = m_storePath.isolatedCopy(), completionHandler = WTF::move(completionHandler), cssSelectorsAllowed, progress = WTF::move(progress)] mutable {
        if (cssSelectorsAllowed == WebCore::ContentExtensions::CSSSelectorsAllowed::No) {
            auto parsedRulesOnBackgroundQueue = WebCore::ContentExtensions::parseRuleList(json, cssSelectorsAllowed);
            if (!parsedRulesOnBackgroundQueue.has_value()) {
                RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), error = parsedRulesOnBackgroundQueue.error(), completionHandler = WTF::move(completionHandler)] mutable {
                    completionHandler(nullptr, error);
                });
                return;
            }

            parsedRules = parsedRulesOnBackgroundQueue.value();
        }

        auto result = compiledToFile(WTF::move(json), WTF::move(parsedRules), filePath, WTF::move(progress));

        if (!result.has_value()) {
            RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), error = WTF::move(result.error()), completionHandler = WTF::move(completionHandler)] () mutable {
                completionHandler(nullptr, error);
            });
            return;
        }

        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), identifier = WTF::move(identifier), data = WTF::move(result.value()), completionHandler = WTF::move(completionHandler)] () mutable {
            auto contentRuleList = createExtension(WTF::move(identifier), WTF::move(data));
            completionHandler(contentRuleList.ptr(), { });
        });
    });
}

void ContentRuleListStore::removeContentRuleList(WTF::String&& identifier, CompletionHandler<void(std::error_code)> completionHandler)
{
    auto filePath = constructedPath(m_storePath, identifier);
    removeContentRuleListFile(WTF::move(filePath), WTF::move(completionHandler));
}

void ContentRuleListStore::removeContentRuleListFile(WTF::String&& filePath, CompletionHandler<void(std::error_code)> completionHandler)
{
    ASSERT(RunLoop::isMain());

    m_workQueue->dispatch([protectedThis = Ref { *this }, filePath = WTF::move(filePath).isolatedCopy(), completionHandler = WTF::move(completionHandler)]() mutable {
        auto complete = [protectedThis = WTF::move(protectedThis), completionHandler = WTF::move(completionHandler)](std::error_code error) mutable {
            RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), completionHandler = WTF::move(completionHandler), error = WTF::move(error)] () mutable {
                completionHandler(error);
            });
        };

        if (!deleteFile(filePath.impl()))
            return complete(Error::RemoveFailed);
        complete({ });
    });
}

void ContentRuleListStore::synchronousRemoveAllContentRuleLists()
{
    for (const auto& fileName : listDirectory(m_storePath.impl()))
        deleteFile(FileSystem::pathByAppendingComponent(m_storePath, fileName));
}

void ContentRuleListStore::invalidateContentRuleListVersion(const WTF::String& identifier)
{
    auto fileHandle = openFile(constructedPath(m_storePath, identifier).impl(), FileOpenMode::ReadWrite);
    if (!fileHandle)
        return;

    ContentRuleListMetaData header;

    if (fileHandle.read(asMutableByteSpan(header)) != sizeof(header))
        return;

    // Invalidate the version by setting it to one less than the current version.
    header.version = CurrentContentRuleListFileVersion - 1;

    if (!fileHandle.seek(0, FileSeekOrigin::Beginning))
        return;

    auto bytesWritten = fileHandle.write(asByteSpan(header));
    ASSERT_UNUSED(bytesWritten, bytesWritten == sizeof(header));
}

void ContentRuleListStore::corruptContentRuleListHeader(const WTF::String& identifier, bool usingCurrentVersion)
{
    auto fileHandle = openFile(constructedPath(m_storePath, identifier).impl(), FileOpenMode::ReadWrite);
    if (!fileHandle)
        return;

    static WeakRandom random;

    ContentRuleListMetaData invalidHeader = { CurrentContentRuleListFileVersion - 1, random.getUint64(), random.getUint64(), random.getUint64(), random.getUint64(), random.getUint64() };
    if (usingCurrentVersion)
        invalidHeader.version = CurrentContentRuleListFileVersion;

    auto bytesWritten = fileHandle.write(asByteSpan(invalidHeader));
    ASSERT_UNUSED(bytesWritten, bytesWritten == sizeof(invalidHeader));
}

void ContentRuleListStore::corruptContentRuleListActionsMatchingEverything(const WTF::String& identifier)
{
    auto path = constructedPath(m_storePath, identifier);
    if (!FileSystem::makeSafeToUseMemoryMapForPath(path.impl()))
        return;
    auto fileData = mapFile(path);
    if (fileData.isNull())
        return;
    auto metaData = decodeContentRuleListMetaData(fileData);
    if (!metaData)
        return;

    auto fileHandle = openFile(constructedPath(m_storePath, identifier).impl(), FileOpenMode::ReadWrite);
    if (!fileHandle)
        return;

    size_t headerAndSourceSize = headerSize(metaData->version) + metaData->sourceSize;
    size_t actionsOffset = headerAndSourceSize;
    size_t urlFiltersOffset = actionsOffset + metaData->actionsSize;
    size_t dfaFirstInstructionOffset = urlFiltersOffset + sizeof(WebCore::ContentExtensions::DFAHeader);
    size_t urlFilterLocationOffset = dfaFirstInstructionOffset + 1;

    if (!fileHandle.seek(urlFilterLocationOffset, FileSeekOrigin::Beginning))
        return;

    // FIXME: we should check data[dfaFirstInstructionOffset] & DFABytecodeActionSizeMask) to decide how many bytes
    std::array<uint8_t, 3> values { 0xFF, 0xFF, 0xFF };
    fileHandle.write(asByteSpan(values));
}

void ContentRuleListStore::invalidateContentRuleListHeader(const WTF::String& identifier)
{
    auto fileHandle = openFile(constructedPath(m_storePath, identifier).impl(), FileOpenMode::ReadWrite);
    if (!fileHandle)
        return;

    std::array<uint8_t, currentVersionFileHeaderSize> invalidHeader;
    invalidHeader.fill(0xFF);

    auto bytesWritten = fileHandle.write(asByteSpan(invalidHeader));
    ASSERT_UNUSED(bytesWritten, bytesWritten == sizeof(invalidHeader));
}

void ContentRuleListStore::getContentRuleListSource(WTF::String&& identifier, CompletionHandler<void(WTF::String&&)> completionHandler)
{
    ASSERT(RunLoop::isMain());

    m_workQueue->dispatch([protectedThis = Ref { *this }, filePath = constructedPath(m_storePath, identifier).isolatedCopy(), completionHandler = WTF::move(completionHandler)]() mutable {
        auto complete = [protectedThis = WTF::move(protectedThis), completionHandler = WTF::move(completionHandler)](WTF::String&& source) mutable {
            RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), completionHandler = WTF::move(completionHandler), source = WTF::move(source).isolatedCopy()] () mutable {
                completionHandler(WTF::move(source));
            });
        };

        auto contentRuleList = openAndMapContentRuleList(filePath);
        if (!contentRuleList)
            return complete({ });

        complete(getContentRuleListSourceFromMappedFile(*contentRuleList));
    });
}

const std::error_category& contentRuleListStoreErrorCategory()
{
    class ContentRuleListStoreErrorCategory : public std::error_category {
        const char* name() const noexcept final
        {
            return "content extension store";
        }

        std::string message(int errorCode) const final
        {
            switch (static_cast<ContentRuleListStore::Error>(errorCode)) {
            case ContentRuleListStore::Error::LookupFailed:
                return "Unspecified error during lookup.";
            case ContentRuleListStore::Error::VersionMismatch:
                return "Version of file does not match version of interpreter.";
            case ContentRuleListStore::Error::CompileFailed:
                return "Unspecified error during compile.";
            case ContentRuleListStore::Error::RemoveFailed:
                return "Unspecified error during remove.";
            }

            return std::string();
        }
    };

    static NeverDestroyed<ContentRuleListStoreErrorCategory> contentRuleListErrorCategory;
    return contentRuleListErrorCategory;
}

} // namespace API

#endif // ENABLE(CONTENT_EXTENSIONS)
