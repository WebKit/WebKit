/*
 * Copyright (C) 2008-2021 Apple Inc. All rights reserved.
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
#include "SQLiteStorageArea.h"

#include "Logging.h"
#include <WebCore/SQLiteDatabase.h>
#include <WebCore/SQLiteFileSystem.h>
#include <WebCore/SQLiteStatement.h>
#include <WebCore/SQLiteTransaction.h>
#include <WebCore/StorageMap.h>
#include <wtf/Assertions.h>
#include <wtf/Borrow.h>
#include <wtf/FileSystem.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SQLiteStorageArea);

constexpr Seconds transactionDuration { 500_ms };
constexpr unsigned maximumSizeForValuesKeptInMemory { 1 * KB };
constexpr auto createItemTableStatementAlternative = "CREATE TABLE IF NOT EXISTS ItemTable (key TEXT UNIQUE ON CONFLICT REPLACE, value BLOB NOT NULL ON CONFLICT FAIL)"_s;
constexpr auto createItemTableStatement = "CREATE TABLE ItemTable (key TEXT UNIQUE ON CONFLICT REPLACE, value BLOB NOT NULL ON CONFLICT FAIL)"_s;
constexpr auto countItemsQuery = "SELECT COUNT(*) FROM ItemTable"_s;
constexpr auto deleteItemQuery = "DELETE FROM ItemTable WHERE key=?"_s;
constexpr auto deleteAllItemsQuery = "DELETE FROM ItemTable"_s;
constexpr auto getItemQuery = "SELECT value FROM ItemTable WHERE key=?"_s;
constexpr auto getAllItemsQuery = "SELECT key, value FROM ItemTable"_s;
constexpr auto setItemQuery = "INSERT INTO ItemTable VALUES (?, ?)"_s;

Ref<SQLiteStorageArea> SQLiteStorageArea::create(unsigned quota, const WebCore::ClientOrigin& origin, const String& path, Ref<WorkQueue>&& workQueue)
{
    return adoptRef(*new SQLiteStorageArea(quota, origin, path, WTF::move(workQueue)));
}

SQLiteStorageArea::SQLiteStorageArea(unsigned quota, const WebCore::ClientOrigin& origin, const String& path, Ref<WorkQueue>&& workQueue)
    : StorageAreaBase(quota, origin)
    , m_path(path)
    , m_queue(WTF::move(workQueue))
{
    assertIsCurrent(m_queue.get());
}

void SQLiteStorageArea::close()
{
    assertIsCurrent(m_queue.get());

    m_cache = std::nullopt;
    m_cacheSize = std::nullopt;
    commitTransactionIfNecessary();
    m_database = nullptr;
}

SQLiteStorageArea::~SQLiteStorageArea()
{
    assertIsCurrent(m_queue.get());

    bool databaseIsEmpty = isEmpty();
    close();
    if (databaseIsEmpty) {
        RELEASE_LOG(Storage, "SQLiteStorageArea::~SQLiteStorageArea deletes empty database file %" PRIVATE_LOG_STRING, m_path);
        WebCore::SQLiteFileSystem::deleteDatabaseFile(m_path);
    }
}

bool SQLiteStorageArea::isEmpty()
{
    assertIsCurrent(m_queue.get());

    if (m_cache)
        return m_cache->isEmpty();

    if (!prepareDatabase(ShouldCreateIfNotExists::No))
        return true;

    if (!m_database)
        return true;

    auto count = protect(m_database)->statement(countItemsQuery).executeWithResult<int>();
    if (!count) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::isEmpty failed on executing statement (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
        handleDatabaseErrorIfNeeded(count.error());
        return true;
    }

    return !*count;
}

void SQLiteStorageArea::clear()
{
    assertIsCurrent(m_queue.get());

    close();
    RELEASE_LOG(Storage, "SQLiteStorageArea::clear deletes database file %" PRIVATE_LOG_STRING, m_path);
    WebCore::SQLiteFileSystem::deleteDatabaseFile(m_path);
    notifyListenersAboutClear();
}

bool SQLiteStorageArea::createTableIfNecessary()
{
    if (!m_database)
        return false;

    CheckedRef database = *m_database;
    String statement = database->tableSQL("ItemTable"_s);
    if (statement == createItemTableStatement || statement == createItemTableStatementAlternative)
        return true;

    // Table exists but statement is wrong; drop it.
    if (!statement.isEmpty()) {
        if (database->execute(WebCore::CacheStatement::No, "DROP TABLE ItemTable"_s) != SQLITE_DONE) {
            RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::createTableIfNecessary failed to drop existing item table (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
            return false;
        }
    }

    // Table does not exist.
    if (database->execute(WebCore::CacheStatement::No, createItemTableStatement) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::createTableIfNecessary failed to create item table (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
        return false;
    }

    return true;
}

enum class ShouldCreateParentDirectory : bool { No, Yes };
static std::expected<UniqueRef<WebCore::SQLiteDatabase>, int> createAndOpenDatabase(const String& path, ShouldCreateParentDirectory shouldCreateParentDirectory = ShouldCreateParentDirectory::No)
{
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    if (shouldCreateParentDirectory == ShouldCreateParentDirectory::Yes)
        FileSystem::makeAllDirectories(FileSystem::parentPath(path));
    bool opened = database->open(path, WebCore::SQLiteDatabase::OpenMode::ReadWriteCreate, WebCore::SQLiteDatabase::OpenOptions::CanSuspendWhileLocked);
    if (!opened)
        return makeUnexpected(database->lastError());

    return database;
}

bool SQLiteStorageArea::prepareDatabase(ShouldCreateIfNotExists shouldCreateIfNotExists)
{
    if (m_database && m_database->isOpen())
        return true;

    m_database = nullptr;
    bool databaseExists = FileSystem::fileExists(m_path);
    if (shouldCreateIfNotExists == ShouldCreateIfNotExists::No && !databaseExists)
        return true;

    auto openResult = createAndOpenDatabase(m_path, ShouldCreateParentDirectory::Yes);
    if (!openResult && handleDatabaseErrorIfNeeded(openResult.error()) == IsDatabaseDeleted::Yes) {
        databaseExists = false;
        if (shouldCreateIfNotExists == ShouldCreateIfNotExists::No)
            return true;

        // Try again after deleting corrupted database file.
        openResult = createAndOpenDatabase(m_path);
    }

    if (!openResult) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::prepareDatabase failed to open database at '%s'", m_path);
        return false;
    }

    m_database = openResult.value().moveToUniquePtr();

    // Since a WorkQueue isn't bound to a specific thread, we need to disable threading check.
    // We will never access the database from different threads simultaneously.
    m_database->disableThreadingChecks();

    if (!createTableIfNecessary()) {
        m_database = nullptr;
        return false;
    }

    if (!databaseExists) {
        m_cache = HashMap<String, Value> { };
        m_cacheSize = 0;
    }

    return true;
}

void SQLiteStorageArea::startTransactionIfNecessary()
{
    ASSERT(m_database);

    if (!m_transaction || m_transaction->wasRolledBackBySqlite())
        m_transaction = makeUnique<WebCore::SQLiteTransaction>(*protect(m_database));

    if (m_transaction->inProgress())
        return;
    m_transaction->begin();

    m_queue->dispatchAfter(transactionDuration, [weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->commitTransactionIfNecessary();
    });
}

std::expected<String, StorageError> SQLiteStorageArea::getItem(const String& key)
{
    if (m_cache) {
        auto value = m_cache->getOptional(key);
        if (!value)
            return makeUnexpected(StorageError::ItemNotFound);

        if (auto* valueString = std::get_if<String>(&*value)) {
            ASSERT(!valueString->isNull());
            return WTF::move(*valueString);
        }
    }

    return getItemFromDatabase(key);
}

std::expected<String, StorageError> SQLiteStorageArea::getItemFromDatabase(const String& key)
{
    if (!prepareDatabase(ShouldCreateIfNotExists::No))
        return makeUnexpected(StorageError::Database);

    if (!m_database)
        return makeUnexpected(StorageError::ItemNotFound);

    auto result = protect(m_database)->statement(getItemQuery, key).with([](WebCore::SQLiteStatement& statement) -> std::expected<String, int> {
        int stepResult = statement.step();
        if (stepResult == SQLITE_ROW)
            return statement.columnBlobAsString(0);
        return makeUnexpected(stepResult);
    });
    if (result)
        return WTF::move(*result);

    if (result.error() == SQLITE_DONE)
        return makeUnexpected(StorageError::ItemNotFound);

    RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::getItemFromDatabase failed on executing statement (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
    handleDatabaseErrorIfNeeded(result.error());
    return makeUnexpected(StorageError::Database);
}

HashMap<String, String> SQLiteStorageArea::allItems()
{
    assertIsCurrent(m_queue.get());

    if (!prepareDatabase(ShouldCreateIfNotExists::No) || !m_database)
        return HashMap<String, String> { };

    HashMap<String, String> items;
    if (m_cache) {
        items.reserveInitialCapacity(m_cache->size());
        for (auto& key : copyToVector(m_cache->keys())) {
            if (!m_cache) {
                RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::allItems cache deleted during read from cache");
                return { };
            }

            auto value = m_cache->getOptional(key);
            RELEASE_ASSERT(value);

            if (auto* valueString = std::get_if<String>(&*value)) {
                ASSERT(!valueString->isNull());
                items.add(key, WTF::move(*valueString));
                continue;
            }

            auto result = getItemFromDatabase(key);
            if (result.has_value())
                items.add(key, result.value());
            else {
                RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::allItems failed during read from cache (%hhu)" PUBLIC_LOG_STRING, static_cast<uint8_t>(result.error()));
                return { };
            }
        }
        return items;
    }

    // Import from database.
    auto result = protect(m_database)->statement(getAllItemsQuery).with([&](WebCore::SQLiteStatement& statement) {
        m_cache = HashMap<String, Value> { };
        m_cacheSize = 0;
        int stepResult = statement.step();
        while (stepResult == SQLITE_ROW) {
            String key = statement.columnText(0);
            String value = statement.columnBlobAsString(1);
            if (!key.isNull() && !value.isNull()) {
                items.add(key, value);
                updateCacheIfNeeded(WTF::move(key), WTF::move(value));
            }

            stepResult = statement.step();
        }
        return stepResult;
    });
    if (!result) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::allItems failed on creating statement (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
        handleDatabaseErrorIfNeeded(result.error());
        return { };
    }

    if (*result != SQLITE_DONE) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::allItems failed on executing statement (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
        handleDatabaseErrorIfNeeded(*result);
    }

    return items;
}

std::expected<void, StorageError> SQLiteStorageArea::setItem(std::optional<IPC::Connection::UniqueID> connection, std::optional<StorageAreaImplIdentifier> storageAreaImplID, String&& key, String&& value, const String& urlString)
{
    assertIsCurrent(m_queue.get());

    if (!prepareDatabase(ShouldCreateIfNotExists::Yes))
        return makeUnexpected(StorageError::Database);

    if (!requestSpace(key, value))
        return makeUnexpected(StorageError::QuotaExceeded);

    startTransactionIfNecessary();

    auto getItemResult = getItem(key);

    String oldValue;
    if (getItemResult.has_value()) {
        oldValue = getItemResult.value();
    } else if (getItemResult.error() != StorageError::ItemNotFound)
        return makeUnexpected(getItemResult.error()); // Database error.

    int result = protect(m_database)->execute(setItemQuery, key, WebCore::SQLiteUTF16Blob { value });
    if (result != SQLITE_DONE) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::setItem failed on executing statement (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
        handleDatabaseErrorIfNeeded(result);
        return makeUnexpected(StorageError::Database);
    }

    if (connection && storageAreaImplID)
        dispatchEvents(*connection, *storageAreaImplID, key, oldValue, value, urlString);
    updateCacheIfNeeded(key, value);

    return { };
}

std::expected<void, StorageError> SQLiteStorageArea::removeItem(IPC::Connection::UniqueID connection, StorageAreaImplIdentifier storageAreaImplID, const String& key, const String& urlString)
{
    assertIsCurrent(m_queue.get());

    if (!prepareDatabase(ShouldCreateIfNotExists::No))
        return makeUnexpected(StorageError::Database);

    if (!m_database)
        return makeUnexpected(StorageError::ItemNotFound);

    startTransactionIfNecessary();
    String oldValue;
    if (auto valueOrError = getItem(key))
        oldValue = valueOrError.value();
    else
        return makeUnexpected(StorageError::ItemNotFound);

    int result = protect(m_database)->execute(deleteItemQuery, key);
    if (result != SQLITE_DONE) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::removeItem failed on executing statement (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
        handleDatabaseErrorIfNeeded(result);

        return makeUnexpected(StorageError::Database);
    }

    dispatchEvents(connection, storageAreaImplID, key, oldValue, String(), urlString);
    updateCacheIfNeeded(key, { });

    return { };
}

std::expected<void, StorageError> SQLiteStorageArea::clear(IPC::Connection::UniqueID connection, StorageAreaImplIdentifier storageAreaImplID, const String& urlString)
{
    assertIsCurrent(m_queue.get());

    if (!prepareDatabase(ShouldCreateIfNotExists::No))
        return makeUnexpected(StorageError::Database);

    if (m_cache && m_cache->isEmpty())
        return makeUnexpected(StorageError::ItemNotFound);

    if (m_cache) {
        m_cache->clear();
        m_cacheSize = 0;
    }

    if (!m_database)
        return makeUnexpected(StorageError::ItemNotFound);

    startTransactionIfNecessary();

    int result = protect(m_database)->execute(deleteAllItemsQuery);
    if (result != SQLITE_DONE) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::clear failed on executing statement (%d) - %" PUBLIC_LOG_STRING, m_database->lastError(), m_database->lastErrorMsg());
        handleDatabaseErrorIfNeeded(result);

        return makeUnexpected(StorageError::Database);
    }

    if (protect(m_database)->lastChanges() <= 0)
        return makeUnexpected(StorageError::ItemNotFound);

    dispatchEvents(connection, storageAreaImplID, String(), String(), String(), urlString);

    return { };
}

void SQLiteStorageArea::commitTransactionIfNecessary()
{
    if (auto transaction = std::exchange(m_transaction, nullptr))
        transaction->commit();
}

void SQLiteStorageArea::handleLowMemoryWarning()
{
    assertIsCurrent(m_queue.get());

    if (CheckedPtr database = m_database.get())
        database->releaseMemory();
}

SQLiteStorageArea::IsDatabaseDeleted SQLiteStorageArea::handleDatabaseErrorIfNeeded(int databaseError)
{
    if ((databaseError & 0XFF) == SQLITE_IOERR) {
        close();
        return IsDatabaseDeleted::No;
    }

    if (databaseError == SQLITE_CORRUPT || databaseError == SQLITE_NOTADB) {
        close();

        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::handleDatabaseCorruption deletes corrupted database file '%s'", m_path);
        WebCore::SQLiteFileSystem::deleteDatabaseFile(m_path);
        return IsDatabaseDeleted::Yes;
    }

    return IsDatabaseDeleted::No;
}

void SQLiteStorageArea::updateCacheIfNeeded(const String& key, const String& value)
{
    if (!m_cache)
        return;

    ASSERT(m_cacheSize);
    bool itemExists = false;
    unsigned oldKeySize = 0;
    unsigned oldValueSize = 0;
    unsigned keySize = key.sizeInBytes();
    unsigned valueSize = value.sizeInBytes();
    {
        Borrow cache { *m_cache };
        auto iter = cache->find(key);
        itemExists = iter != cache->end();
        if (itemExists) {
            oldKeySize = iter->key.sizeInBytes();
            WTF::switchOn(iter->value, [&](unsigned valueSize) {
                oldValueSize = valueSize;
            }, [&](const String& value) {
                oldValueSize = value.sizeInBytes();
            });
        }
    }

    CheckedUint32 newCacheSize = *m_cacheSize;
    // Null value means to remove.
    if (value.isNull()) {
        m_cache->remove(key);
        newCacheSize -= oldKeySize;
        newCacheSize -= oldValueSize;
    } else {
        if (valueSize > maximumSizeForValuesKeptInMemory)
            m_cache->set(key, valueSize);
        else
            m_cache->set(key, value);
        newCacheSize -= oldKeySize;
        newCacheSize -= oldValueSize;
        newCacheSize += itemExists ? oldKeySize : keySize;
        newCacheSize += valueSize;
    }

    if (newCacheSize.hasOverflowed()) {
        RELEASE_LOG_ERROR(Storage, "SQLiteStorageArea::updateCacheIfNeeded newCacheSize has overflowed: cacheSize - %u, oldKeySize - %u, oldValueSize - %u, keySize - %u, valueSize - %u, will recompute", *m_cacheSize, oldKeySize, oldValueSize, keySize, valueSize);
        newCacheSize = 0;
        for (auto& value : borrow(*m_cache).values()) {
            WTF::switchOn(value, [&](unsigned size) {
                newCacheSize += size;
            }, [&](const String& value) {
                newCacheSize += value.sizeInBytes();
            });
        }
    }

    m_cacheSize = newCacheSize;
}

bool SQLiteStorageArea::requestSpace(const String& key, const String& value)
{
    ASSERT(m_database && m_database->isOpen());
    if (!m_cache)
        return key.sizeInBytes() + value.sizeInBytes() <= quota();

    if (value.isNull())
        return true;

    ASSERT(m_cacheSize);
    CheckedUint32 newCacheSize = *m_cacheSize;
    Borrow cache { *m_cache };
    auto iter = cache->find(key);
    if (iter == cache->end())
        newCacheSize += key.sizeInBytes();
    else {
        auto oldValueSize = WTF::switchOn(iter->value, [](unsigned valueSize) {
            return valueSize;
        }, [](const String& value) {
            return value.sizeInBytes();
        });
        newCacheSize -= oldValueSize;
    }
    newCacheSize += value.sizeInBytes();
    if (newCacheSize.hasOverflowed())
        return false;

    return newCacheSize <= quota();
}

} // namespace WebKit
