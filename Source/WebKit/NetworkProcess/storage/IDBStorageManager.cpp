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
#include "IDBStorageManager.h"

#include "IDBStorageRegistry.h"
#include "Logging.h"
#include <WebCore/IDBRequestData.h>
#include <WebCore/IDBServer.h>
#include <WebCore/MemoryIDBBackingStore.h>
#include <WebCore/SQLiteFileSystem.h>
#include <WebCore/SQLiteIDBBackingStore.h>
#include <WebCore/SQLiteMemoryIDBBackingStore.h>
#include <algorithm>
#include <wtf/Borrow.h>
#include <wtf/TZoneMalloc.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(IDBStorageManager);

static bool migrateOriginDataImpl(StringImpl* oldOriginDirectory, StringImpl* newOriginDirectory, NOESCAPE const Function<RefPtr<StringImpl>(StringImpl*)>& createFileNameFunction)
{
    if (isEmpty(oldOriginDirectory) || !FileSystem::fileExists(oldOriginDirectory))
        return true;

    const auto fileNames = FileSystem::listDirectory(oldOriginDirectory);
    if (fileNames.isEmpty()) {
        FileSystem::deleteEmptyDirectory(oldOriginDirectory);
        return true;
    }

    FileSystem::makeAllDirectories(newOriginDirectory);
    bool allMoved = true;
    for (auto& name : fileNames) {
        // This is an origin directory for third-party data.
        if (auto origin = WebCore::SecurityOriginData::fromDatabaseIdentifier(name))
            continue;

        // Do not overwrite existing files.
        auto newPath = FileSystem::pathByAppendingComponent(newOriginDirectory, createFileNameFunction(name));
        if (FileSystem::fileExists(newPath))
            continue;

        auto oldPath = FileSystem::pathByAppendingComponent(oldOriginDirectory, name);
        allMoved &= FileSystem::moveFile(oldPath, newPath);
    }

    FileSystem::deleteEmptyDirectory(oldOriginDirectory);
    return allMoved;
}

void IDBStorageManager::createVersionDirectoryIfNeeded(StringImpl* rootDirectory)
{
    if (isEmpty(rootDirectory))
        return;

    bool oldVersionDirectoryExists = false;
    Vector<RefPtr<StringImpl>> oldVersionNames;
    const auto fileNames = FileSystem::listDirectory(rootDirectory);
    for (auto& name : fileNames) {
        if (equal(name, "v0"_s))
            oldVersionDirectoryExists = true;
        if (!equal(name, "v0"_s) && !equal(name, "v1"_s)) {
            if (auto origin = WebCore::SecurityOriginData::fromDatabaseIdentifier(name))
                oldVersionNames.append(name);
        }
    }

    if (oldVersionNames.isEmpty() && !oldVersionDirectoryExists)
        return;

    // Delete file or symlink named v0.
    auto oldVersionDirectory = FileSystem::pathByAppendingComponent(rootDirectory, "v0"_s);
    if (auto fileType = FileSystem::fileType(oldVersionDirectory)) {
        // v0 should not be a file in normal case.
        if (*fileType == FileSystem::FileType::Regular) {
            FileSystem::deleteFile(oldVersionDirectory);
            oldVersionDirectoryExists = false;
        } else if (*fileType == FileSystem::FileType::SymbolicLink) {
            FileSystem::deleteNonEmptyDirectory(oldVersionDirectory);
            oldVersionDirectoryExists = false;
        }
    }

    if (oldVersionNames.isEmpty()) {
        if (oldVersionDirectoryExists)
            FileSystem::deleteEmptyDirectory(oldVersionDirectory);
        return;
    }

    // Migrate data to v0 directory.
    if (!oldVersionDirectoryExists)
        FileSystem::makeAllDirectories(oldVersionDirectory);

    for (auto& name : borrow(oldVersionNames)) {
        auto oldPath = FileSystem::pathByAppendingComponent(rootDirectory, name);
        auto newPath = FileSystem::pathByAppendingComponent(oldVersionDirectory, name);
        FileSystem::moveFile(oldPath, newPath);
    }
}

RefPtr<StringImpl> IDBStorageManager::idbStorageOriginDirectory(StringImpl* rootDirectory, const WebCore::ClientOrigin& origin)
{
    if (isEmpty(rootDirectory))
        return emptyString();

    auto originDirectory = WebCore::IDBDatabaseIdentifier::optionalDatabaseDirectoryRelativeToRoot(origin, rootDirectory, "v1"_s);
    if (isEmpty(originDirectory))
        return emptyString();

    auto oldOriginDirectory = WebCore::IDBDatabaseIdentifier::optionalDatabaseDirectoryRelativeToRoot(origin, rootDirectory, "v0"_s);
    if (isEmpty(oldOriginDirectory))
        return emptyString();

    migrateOriginDataImpl(oldOriginDirectory, originDirectory, [](StringImpl* name) {
        return WebCore::SQLiteFileSystem::computeHashForFileName(WebCore::IDBServer::SQLiteIDBBackingStore::decodeDatabaseName(name));
    });

    return originDirectory;
}

uint64_t IDBStorageManager::idbStorageSize(StringImpl* originDirectory)
{
    if (isEmpty(originDirectory))
        return 0;

    return WebCore::IDBServer::SQLiteIDBBackingStore::databasesSizeForDirectory(originDirectory);
}

static void getOriginsForVersion(StringImpl* versionPath, HashSet<WebCore::ClientOrigin>& origins)
{
    for (auto& topDatabaseIdentifier : FileSystem::listDirectory(versionPath)) {
        auto topOrigin = WebCore::SecurityOriginData::fromDatabaseIdentifier(topDatabaseIdentifier);
        if (!topOrigin)
            continue;

        auto topOriginDirectory = FileSystem::pathByAppendingComponent(versionPath, topDatabaseIdentifier);
        for (auto& databaseIdentifier : FileSystem::listDirectory(topOriginDirectory)) {
            auto originDirectory = FileSystem::pathByAppendingComponent(topOriginDirectory, databaseIdentifier);
            if (FileSystem::deleteEmptyDirectory(originDirectory))
                continue;

            auto clientOrigin = WebCore::SecurityOriginData::fromDatabaseIdentifier(databaseIdentifier);
            // This is not origin directory, but may be database directory.
            if (!clientOrigin) {
                origins.add(WebCore::ClientOrigin { *topOrigin, *topOrigin });
                continue;
            }

            origins.add(WebCore::ClientOrigin { *topOrigin, *clientOrigin });
        }

        // We may have deleted empty children directories above, which make this directory empty.
        FileSystem::deleteEmptyDirectory(topOriginDirectory);
    }
}

HashSet<WebCore::ClientOrigin> IDBStorageManager::originsOfIDBStorageData(StringImpl* rootDirectory)
{
    HashSet<WebCore::ClientOrigin> origins;
    if (isEmpty(rootDirectory))
        return origins;

    getOriginsForVersion(FileSystem::pathByAppendingComponent(rootDirectory, "v0"_s), origins);
    getOriginsForVersion(FileSystem::pathByAppendingComponent(rootDirectory, "v1"_s), origins);

    return origins;
}

bool IDBStorageManager::migrateOriginData(StringImpl* oldOriginDirectory, StringImpl* newOriginDirectory)
{
    return migrateOriginDataImpl(oldOriginDirectory, newOriginDirectory, [](StringImpl* name) {
        return name;
    });
}

IDBStorageManager::IDBStorageManager(WorkQueue& queue, StringImpl* path, IDBStorageRegistry& registry, QuotaCheckFunction&& quotaCheckFunction, bool useSQLiteMemoryBackingStore)
    : m_path(path)
    , m_registry(registry)
    , m_quotaCheckFunction(WTF::move(quotaCheckFunction))
    , m_useSQLiteMemoryBackingStore(useSQLiteMemoryBackingStore)
    , m_queue(queue)
{
}

IDBStorageManager::~IDBStorageManager()
{
    m_isClosing = true;
    for (auto& database : m_databases.values())
        database->immediateClose();
}

bool IDBStorageManager::isActive() const
{
    return !m_databases.isEmpty();
}

bool IDBStorageManager::hasDataInMemory() const
{
    return std::ranges::any_of(m_databases.values(), [&](auto& database) {
        return database->hasDataInMemory();
    });
}

void IDBStorageManager::closeDatabasesForDeletion()
{
    for (auto& database : m_databases.values())
        database->immediateClose();

    m_databases.clear();
}

void IDBStorageManager::stopDatabaseActivitiesForSuspend()
{
    if (isEmpty(m_path))
        return;

    for (auto& database : m_databases.values()) {
        // Only stop databases with non-ephemeral backing store that can hold database file lock.
        if (!database->identifier().isTransient())
            database->abortActiveTransactions();
    }
}

WebCore::IDBServer::UniqueIDBDatabase& IDBStorageManager::getOrCreateUniqueIDBDatabase(const WebCore::IDBDatabaseIdentifier& identifier) LIFETIME_BOUND
{
    auto addResult = m_databases.add(identifier, nullptr);
    if (addResult.isNewEntry)
        addResult.iterator->value = makeUnique<WebCore::IDBServer::UniqueIDBDatabase>(m_queue, *this, identifier);

    return *addResult.iterator->value;
}

void IDBStorageManager::openDatabase(WebCore::IDBServer::IDBConnectionToClient& connectionToClient, const WebCore::IDBOpenRequestData& requestData)
{
    CheckedRef database = getOrCreateUniqueIDBDatabase(requestData.databaseIdentifier());
    database->openDatabaseConnection(connectionToClient, requestData);
}

void IDBStorageManager::deleteDatabase(WebCore::IDBServer::IDBConnectionToClient& connectionToClient, const WebCore::IDBOpenRequestData& requestData)
{
    WebCore::IDBDatabaseIdentifier databaseIdentifier;
    {
        CheckedRef database = getOrCreateUniqueIDBDatabase(requestData.databaseIdentifier());
        database->handleDelete(connectionToClient, requestData);

        // This database is created for deletion.
        if (!database->tryClose())
            return;
        databaseIdentifier = database->identifier();
    }
    m_databases.remove(databaseIdentifier);
}

Vector<WebCore::IDBDatabaseNameAndVersion> IDBStorageManager::getAllDatabaseNamesAndVersions()
{
    Vector<WebCore::IDBDatabaseNameAndVersion> result;
    HashSet<RefPtr<StringImpl>> visitedDatabasePaths;
    for (auto& database : m_databases.values()) {
        auto path = database->filePath();
        if (!isEmpty(path))
            visitedDatabasePaths.add(path);

        if (auto nameAndVersion = database->nameAndVersion())
            result.append(WTF::move(*nameAndVersion));
    }

    auto databaseIdentifiers = FileSystem::listDirectory(m_path);
    for (auto identifier : databaseIdentifiers) {
        auto databaseDirectory = FileSystem::pathByAppendingComponent(m_path, identifier);
        auto databasePath = WebCore::IDBServer::SQLiteIDBBackingStore::fullDatabasePathForDirectory(databaseDirectory);
        if (visitedDatabasePaths.contains(databasePath))
            continue;

        if (auto nameAndVersion = WebCore::IDBServer::SQLiteIDBBackingStore::databaseNameAndVersionFromFile(databasePath))
            result.append(WTF::move(*nameAndVersion));
    }

    return result;
}

void IDBStorageManager::openDBRequestCancelled(const WebCore::IDBOpenRequestData& requestData)
{
    WebCore::IDBDatabaseIdentifier databaseIdentifier;
    {
        CheckedPtr database = m_databases.get(requestData.databaseIdentifier());
        if (!database)
            return;

        database->openDBRequestCancelled(requestData.requestIdentifier());

        // Database becomes idle after request is cancelled.
        if (!database->tryClose())
            return;
        databaseIdentifier = database->identifier();
    }
    m_databases.remove(databaseIdentifier);
}

void IDBStorageManager::registerConnection(WebCore::IDBServer::UniqueIDBDatabaseConnection& connection)
{
    m_registry->registerConnection(connection);
}

void IDBStorageManager::unregisterConnection(WebCore::IDBServer::UniqueIDBDatabaseConnection& connection)
{
    m_registry->unregisterConnection(connection);
}

void IDBStorageManager::registerTransaction(WebCore::IDBServer::UniqueIDBDatabaseTransaction& transaction)
{
    m_registry->registerTransaction(transaction);
}

void IDBStorageManager::unregisterTransaction(WebCore::IDBServer::UniqueIDBDatabaseTransaction& transaction)
{
    m_registry->unregisterTransaction(transaction);
}

std::unique_ptr<WebCore::IDBServer::IDBBackingStore> IDBStorageManager::createBackingStore(const WebCore::IDBDatabaseIdentifier& identifier)
{
    if (isEmpty(m_path) || identifier.isTransient()) {
        if (m_useSQLiteMemoryBackingStore)
            return makeUnique<WebCore::IDBServer::SQLiteMemoryIDBBackingStore>(identifier);
        return makeUnique<WebCore::IDBServer::MemoryIDBBackingStore>(identifier);
    }

    auto name = WebCore::SQLiteFileSystem::computeHashForFileName(identifier.databaseName());
    return makeUnique<WebCore::IDBServer::SQLiteIDBBackingStore>(identifier, FileSystem::pathByAppendingComponent(m_path, name));
}

void IDBStorageManager::requestSpace(const WebCore::ClientOrigin&, uint64_t size, CompletionHandler<void(bool)>&& completionHandler)
{
    if (m_isClosing)
        return completionHandler(size ? false : true);
    m_quotaCheckFunction(size, WTF::move(completionHandler));
}

void IDBStorageManager::handleLowMemoryWarning()
{
    for (auto& database : m_databases.values())
        database->handleLowMemoryWarning();
}

void IDBStorageManager::tryCloseDatabase(const WebCore::IDBDatabaseIdentifier& identifier)
{
    bool closed = false;
    if (CheckedPtr database = m_databases.get(identifier))
        closed = database->tryClose();

    if (closed) {
        RELEASE_LOG(IndexedDB, "%p - IDBStorageManager::tryCloseDatabase: Closed database", this);
        m_databases.remove(identifier);
    }
}

} // namespace WebKit
