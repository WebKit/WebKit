/*
 * Copyright (C) 2006-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Justin Haygood (jhaygood@reaktix.com)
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */

#include "config.h"
#include "SQLiteDatabase.h"

#include "DatabaseAuthorizer.h"
#include "Logging.h"
#include "MemoryRelease.h"
#include "SQLiteDatabaseTracker.h"
#include "SQLiteExtras.h"
#include "SQLiteFileSystem.h"
#include "SQLiteStatement.h"
#include <bmalloc/BPlatform.h>
#include <mutex>
#include <sqlite3.h>
#include <thread>
#include <wtf/FileSystem.h>
#include <wtf/HashMap.h>
#include <wtf/Lock.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

#define ENABLE_SQLITE_FAST_MALLOC (BENABLE(MALLOC_SIZE) && BENABLE(MALLOC_GOOD_SIZE))

namespace WebCore {

// Active cached statements are marked with SQLiteStatement::m_isInUse:
// - Nested use of the same query falls back to an uncached statement.
// - clearCachedStatements() removes only idle statements so active SQLiteBoundStatements stay valid.
struct SQLiteDatabase::StatementCache {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(StatementCache);
    HashMap<ASCIILiteral, std::unique_ptr<SQLiteStatement>, PtrHash<ASCIILiteral>> statements;
#if ASSERT_ENABLED
    std::atomic<bool> inCacheOperation { false };
    std::atomic<uint32_t> activeThreadID { 0 };
    unsigned activeBoundStatements { 0 };

    auto assertSerialAccess()
    {
        bool wasInCacheOperation = inCacheOperation.exchange(true, std::memory_order_acquire);
        ASSERT_WITH_MESSAGE(!wasInCacheOperation, "Concurrent access to SQLiteDatabase statement cache");
        auto current = currentThreadID();
        auto active = activeThreadID.load(std::memory_order_relaxed);
        ASSERT_WITH_MESSAGE(!active || active == current, "SQLiteDatabase statement cache used from multiple threads concurrently");
        return makeScopeExit([this] {
            inCacheOperation.store(false, std::memory_order_release);
        });
    }
#endif
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(SQLiteDatabase);

static constexpr auto notOpenErrorMessage = "database is not open"_s;

static void unauthorizedSQLFunction(sqlite3_context *context, int, sqlite3_value **)
{
    auto* functionName = static_cast<const char*>(sqlite3_user_data(context));
    sqliteResultError(context, makeUTF8CString(makeString("Function "_s, unsafeSpan(functionName), " is unauthorized"_s)));
}

static void initializeSQLiteIfNecessary()
{
    static std::once_flag flag;
    std::call_once(flag, [] {
        // It should be safe to call this outside of std::call_once, since it is documented to be
        // completely threadsafe. But in the past it was not safe, and the SQLite developers still
        // aren't confident that it really is, and we still support ancient versions of SQLite. So
        // std::call_once is used to stay on the safe side. See bug #143245.

#if OS(DARWIN)
        int ret;
        callOnMainThreadAndWait([&] {
            // In the Network process, this function can be called on a background thread when
            // creating WebKit::ResourceLoadStatisticsStore, which then races with
            // WebKit::NetworkProcess::initializeNetworkProcess(). Since both of those calls query
            // the Darwin user temp directory via confstr(), this should only be called from the
            // main thread.
            ret = sqlite3_initialize();
        });
#else
        // On non-Darwin systems confstr() is MT-safe and it does not try to fiddle with environment
        // variables, and it is better initialize directly. This is true at least on Linux with the
        // supported C libraries (glibc, Musl, uClibc), the "big" BSDs (FreeBSD, NetBSD, OpenBSD),
        // and the Android C library (Bionic) does not even provide confstr().
        int ret = sqlite3_initialize();
#endif

        if (ret != SQLITE_OK) {
#if SQLITE_VERSION_NUMBER >= 3007015
            WTFLogAlways("Failed to initialize SQLite: %s", sqlite3_errstr(ret));
#else
            WTFLogAlways("Failed to initialize SQLite");
#endif
            CRASH();
        }
    });
}

void SQLiteDatabase::useFastMalloc()
{
#if ENABLE(SQLITE_FAST_MALLOC)
    int returnCode = sqlite3_config(SQLITE_CONFIG_LOOKASIDE, 0, 0);
    RELEASE_LOG_ERROR_IF(returnCode != SQLITE_OK, SQLDatabase, "Unable to reduce lookaside buffer size: %d", returnCode);

    static sqlite3_mem_methods fastMallocMethods = {
        [](int n) { return fastMalloc(n); },
        fastFreeCallback,
        [](void *p, int n) { return fastRealloc(p, n); },
        [](void *p) { return static_cast<int>(fastMallocSize(p)); },
        [](int n) { return static_cast<int>(fastMallocGoodSize(n)); },
        [](void*) { return SQLITE_OK; },
        [](void*) { },
        nullptr
    };

    returnCode = sqlite3_config(SQLITE_CONFIG_MALLOC, &fastMallocMethods);
    RELEASE_LOG_ERROR_IF(returnCode != SQLITE_OK, SQLDatabase, "Unable to replace SQLite malloc: %d", returnCode);
#endif
}

SQLiteDatabase::SQLiteDatabase() = default;

SQLiteDatabase::~SQLiteDatabase()
{
    close();
}

bool SQLiteDatabase::open(const String& filename, OpenMode openMode, OptionSet<OpenOptions> options)
{
    initializeSQLiteIfNecessary();
    close();

    auto closeDatabase = makeScopeExit([this, checkedThis = CheckedRef { *this }]() {
        if (!m_db)
            return;

        m_openingThreadID = 0;
        m_openErrorMessage = UTF8CString::unsafeFromUTF8(sqlite3_errmsg(m_db));
        m_openError = sqlite3_errcode(m_db);
        close();
    });

    {
        int flags = SQLITE_OPEN_AUTOPROXY;
        switch (openMode) {
        case OpenMode::ReadOnly:
            flags |= SQLITE_OPEN_READONLY;
            break;
        case OpenMode::ReadWrite:
            flags |= SQLITE_OPEN_READWRITE;
            break;
        case OpenMode::ReadWriteCreate:
            flags |= SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
            break;
        }

        int result = SQLITE_OK;
        {
            SQLiteTransactionInProgressAutoCounter transactionCounter;
            result = sqliteOpen(FileSystem::fileSystemRepresentation(filename), &m_db, flags);
#if PLATFORM(COCOA)
            if (result == SQLITE_OK && options.contains(OpenOptions::CanSuspendWhileLocked))
                SQLiteFileSystem::setCanSuspendLockedFileAttribute(filename);
#else
            UNUSED_PARAM(options);
#endif
        }

        if (result != SQLITE_OK) {
            if (!m_db) {
                m_openError = result;
                m_openErrorMessage = "sqlite_open returned null"_s;
            }
            return false;
        }
    }

    overrideUnauthorizedFunctions();

    m_openingThreadID = currentThreadID();
    if (sqlite3_extended_result_codes(m_db, 1) != SQLITE_OK)
        return false;

    {
        SQLiteTransactionInProgressAutoCounter transactionCounter;
        if (execute(CacheStatement::No, "PRAGMA temp_store = MEMORY;"_s) != SQLITE_DONE)
            LOG_ERROR("SQLite database could not set temp_store to memory");
    }

    if (filename != inMemoryPath()) {
        if (openMode != OpenMode::ReadOnly && !useWALJournalMode())
            return false;

        auto shmFileName = makeString(filename, "-shm"_s);
        if (FileSystem::fileExists(shmFileName) && !FileSystem::isSafeToUseMemoryMapForPath(shmFileName)) {
            RELEASE_LOG_FAULT(SQLDatabase, "Opened an SQLite database with a Class A -shm file. This may trigger a crash when the user locks the device. (%s)", shmFileName);
            if (!FileSystem::makeSafeToUseMemoryMapForPath(shmFileName))
                return false;
        }
    }

    closeDatabase.release();
    return true;
}

static int walAutomaticTruncationHook(void* context, sqlite3* db, const char* dbName, int walPageCount)
{
    UNUSED_PARAM(context);

    static constexpr int checkpointThreshold = 1000; // matches SQLITE_DEFAULT_WAL_AUTOCHECKPOINT

    if (walPageCount >= checkpointThreshold) {
        int newWalPageCount = 0;
        int result = sqlite3_wal_checkpoint_v2(db, dbName, SQLITE_CHECKPOINT_TRUNCATE, &newWalPageCount, nullptr);

#if LOG_DISABLED
        UNUSED_VARIABLE(result);
#else
        if (result != SQLITE_OK || newWalPageCount) {
            LOG(SQLDatabase, "Can't fully checkpoint SQLite db %p", db);

            sqlite3_stmt* stmt = nullptr;
            while ((stmt = sqlite3_next_stmt(db, stmt))) {
                if (sqlite3_stmt_busy(stmt))
                    LOG(SQLDatabase, "SQLite db %p has busy stmt %p blocking checkpoint: %s", db, stmt, sqlite3_sql(stmt));
            }
        }
#endif
    }

    return SQLITE_OK;
}

void SQLiteDatabase::enableAutomaticWALTruncation()
{
    sqlite3_wal_hook(m_db, walAutomaticTruncationHook, nullptr);
}

NODELETE static int checkpointModeValue(SQLiteDatabase::CheckpointMode mode)
{
    switch (mode) {
    case SQLiteDatabase::CheckpointMode::Full:
        return SQLITE_CHECKPOINT_FULL;
    case SQLiteDatabase::CheckpointMode::Truncate:
        return SQLITE_CHECKPOINT_TRUNCATE;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

void SQLiteDatabase::checkpoint(CheckpointMode mode)
{
    SQLiteTransactionInProgressAutoCounter transactionCounter;
    int result = sqlite3_wal_checkpoint_v2(m_db, nullptr, checkpointModeValue(mode), nullptr, nullptr);
    if (result == SQLITE_OK)
        return;

    if (result == SQLITE_BUSY) {
        LOG(SQLDatabase, "SQLite database checkpoint is blocked");
        return;
    }

    LOG_ERROR("SQLite database failed to checkpoint: %s", lastErrorMsg());
}

bool SQLiteDatabase::useWALJournalMode()
{
    m_useWAL = true;
    {
        SQLiteTransactionInProgressAutoCounter transactionCounter;
        auto walResult = statement(CacheStatement::No, "PRAGMA journal_mode=WAL;"_s).with([](SQLiteStatement& statement) -> bool {
            if (statement.step() != SQLITE_ROW)
                return false;

#ifndef NDEBUG
            String mode = statement.columnText(0);
            if (!equalLettersIgnoringASCIICase(mode, "wal"_s)) {
                LOG_ERROR("SQLite database journal_mode should be 'WAL', but is '%s'", mode);
                return false;
            }
#endif
            return true;
        });
        if (!walResult || !*walResult)
            return false;
    }

    // The database can be used even if checkpoint fails, e.g. when there are multiple open database connections.
    checkpoint(CheckpointMode::Truncate);

    return true;
}

void SQLiteDatabase::close()
{
    clearCachedStatements();

    if (m_db) {
        ASSERT_WITH_MESSAGE(!m_statementCount, "All SQLiteTransaction objects should be destroyed before closing the database");

        // FIXME: This is being called on the main thread during JS GC. <rdar://problem/5739818>
        // ASSERT(m_openingThreadID == currentThreadID());
        sqlite3* db = m_db;
        {
            Locker locker { m_databaseClosingMutex };
            m_db = 0;
        }

        int closeResult;
        if (m_useWAL) {
            // Close in the scope of counter as it may acquire lock of database.
            SQLiteTransactionInProgressAutoCounter transactionCounter;
            closeResult = sqlite3_close_v2(db);
        } else
            closeResult = sqlite3_close_v2(db);

        if (closeResult != SQLITE_OK)
            RELEASE_LOG_ERROR(SQLDatabase, "SQLiteDatabase::close: Failed to close database (%d) - %" PUBLIC_LOG_STRING, closeResult, lastErrorMsg());
    }
}

void SQLiteDatabase::overrideUnauthorizedFunctions()
{
    static constexpr auto functionParameters = WTF::toArray<std::pair<ASCIILiteral, int>>({
        { "rtreenode"_s, 2 },
        { "rtreedepth"_s, 1 },
        { "eval"_s, 1 },
        { "eval"_s, 2 },
        { "printf"_s, -1 },
        { "fts3_tokenizer"_s, 1 },
        { "fts3_tokenizer"_s, 2 },
    });

    for (auto& functionParameter : functionParameters)
        sqlite3_create_function(m_db, functionParameter.first, functionParameter.second, SQLITE_UTF8, const_cast<char*>(functionParameter.first.characters()), unauthorizedSQLFunction, 0, 0);
}

void SQLiteDatabase::setFullsync(bool fsync)
{
    if (fsync)
        execute(CacheStatement::No, "PRAGMA fullfsync = 1;"_s);
    else
        execute(CacheStatement::No, "PRAGMA fullfsync = 0;"_s);
}

int64_t SQLiteDatabase::maximumSize()
{
    int64_t maxPageCount = 0;

    {
        Locker locker { m_authorizerLock };
        enableAuthorizer(false);
        maxPageCount = statement(CacheStatement::No, "PRAGMA max_page_count"_s).executeWithResult<int64_t>().value_or(0);
        enableAuthorizer(true);
    }

    return maxPageCount * pageSize();
}

void SQLiteDatabase::setMaximumSize(int64_t size)
{
    if (size < 0)
        size = 0;
    
    int currentPageSize = pageSize();

    ASSERT(currentPageSize || !m_db);
    int64_t newMaxPageCount = currentPageSize ? size / currentPageSize : 0;
    
    Locker locker { m_authorizerLock };
    enableAuthorizer(false);

    if (auto statement = prepareStatementSlow(makeString("PRAGMA max_page_count = "_s, newMaxPageCount))) {
        if (statement->step() != SQLITE_ROW)
            LOG_ERROR("Failed to set maximum size of database to %lli bytes", static_cast<long long>(size));
    } else
        LOG_ERROR("Failed to set maximum size of database to %lli bytes", static_cast<long long>(size));
    enableAuthorizer(true);

}

int SQLiteDatabase::pageSize()
{
    // Since the page size of a database is locked in at creation and therefore cannot be dynamic, 
    // we can cache the value for future use
    if (m_pageSize == -1) {
        Locker locker { m_authorizerLock };
        enableAuthorizer(false);

        m_pageSize = statement(CacheStatement::No, "PRAGMA page_size"_s).executeWithResult<int>().value_or(0);
        
        enableAuthorizer(true);
    }

    return m_pageSize;
}

int64_t SQLiteDatabase::freeSpaceSize()
{
    int64_t freelistCount = 0;

    {
        Locker locker { m_authorizerLock };
        enableAuthorizer(false);
        // Note: freelist_count was added in SQLite 3.4.1.
        freelistCount = statement(CacheStatement::No, "PRAGMA freelist_count"_s).executeWithResult<int64_t>().value_or(0);

        enableAuthorizer(true);
    }

    return freelistCount * pageSize();
}

int64_t SQLiteDatabase::totalSize()
{
    int64_t pageCount = 0;

    {
        Locker locker { m_authorizerLock };
        enableAuthorizer(false);
        pageCount = statement(CacheStatement::No, "PRAGMA page_count"_s).executeWithResult<int64_t>().value_or(0);
        enableAuthorizer(true);
    }

    return pageCount * pageSize();
}

void SQLiteDatabase::setSynchronous(SynchronousPragma sync)
{
    executeCommandSlow(makeString("PRAGMA synchronous = "_s, static_cast<unsigned>(sync)));
}

void SQLiteDatabase::setBusyTimeout(int ms)
{
    if (m_db)
        sqlite3_busy_timeout(m_db, ms);
    else
        LOG(SQLDatabase, "BusyTimeout set on non-open database");
}

void SQLiteDatabase::setBusyHandler(int(*handler)(void*, int))
{
    if (m_db)
        sqlite3_busy_handler(m_db, handler, NULL);
    else
        LOG(SQLDatabase, "Busy handler set on non-open database");
}

int SQLiteDatabase::executeSlow(StringView query)
{
    auto statement = prepareStatementSlow(query);
    if (!statement)
        return lastNonOKError();
    return statement->step();
}

bool SQLiteDatabase::executeCommandSlow(StringView query)
{
    return executeSlow(query) == SQLITE_DONE;
}

bool SQLiteDatabase::tableExists(StringView tableName)
{
    return !tableSQL(tableName).isEmpty();
}

bool SQLiteDatabase::indexExists(StringView indexName)
{
    return !indexSQL(indexName).isEmpty();
}

String SQLiteDatabase::tableSQL(StringView tableName)
{
    if (!isOpen())
        return { };

    return statement(CacheStatement::No, "SELECT sql FROM sqlite_master WHERE type = 'table' AND name = ?;"_s, tableName).executeWithResult<String>().value_or(String { });
}

String SQLiteDatabase::indexSQL(StringView indexName)
{
    if (!isOpen())
        return { };

    return statement(CacheStatement::No, "SELECT sql FROM sqlite_master WHERE type = 'index' AND name = ?;"_s, indexName).executeWithResult<String>().value_or(String { });
}

void SQLiteDatabase::clearAllTables()
{
    clearCachedStatements();

    Vector<String> tables;
    auto listResult = statement(CacheStatement::No, "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%';"_s).with([&](SQLiteStatement& statement) {
        while (statement.step() == SQLITE_ROW)
            tables.append(statement.columnText(0));
    });
    if (!listResult) {
        LOG(SQLDatabase, "Failed to prepare statement to retrieve list of tables from database");
        return;
    }
    for (auto& table : tables) {
        if (!executeCommandSlow(makeString("DROP TABLE "_s, table)))
            LOG(SQLDatabase, "Unable to drop table %s", table);
    }
}

int SQLiteDatabase::runVacuumCommand()
{
    if (execute(CacheStatement::No, "VACUUM;"_s) != SQLITE_DONE)
        LOG(SQLDatabase, "Unable to vacuum database - %s", lastErrorMsg());
    return lastError();
}

int SQLiteDatabase::runIncrementalVacuumCommand()
{
    Locker locker { m_authorizerLock };
    enableAuthorizer(false);

    statement(CacheStatement::No, "PRAGMA incremental_vacuum"_s).with([&](SQLiteStatement& statement) {
        auto ret = statement.step();
        while (ret == SQLITE_ROW)
            ret = statement.step();

        if (ret != SQLITE_DONE)
            LOG(SQLDatabase, "Unable to run incremental vacuum - %s", lastErrorMsg());
    });

    enableAuthorizer(true);
    return lastError();
}

void SQLiteDatabase::interrupt()
{
    Locker locker { m_databaseClosingMutex };
    if (m_db)
        sqlite3_interrupt(m_db);
}

int64_t SQLiteDatabase::lastInsertRowID()
{
    if (!m_db)
        return 0;
    return sqlite3_last_insert_rowid(m_db);
}

int SQLiteDatabase::lastChanges()
{
    if (!m_db)
        return 0;

    return sqlite3_changes(m_db);
}

int SQLiteDatabase::lastError()
{
    return m_db ? sqlite3_errcode(m_db) : m_openError;
}

const char* SQLiteDatabase::lastErrorMsg()
{
    if (m_db)
        return sqlite3_errmsg(m_db);
    return m_openErrorMessage.isNull() ? notOpenErrorMessage : m_openErrorMessage.legacyCStringPointer();
}

#if ASSERT_ENABLED
void SQLiteDatabase::disableThreadingChecks()
{
    // Note that SQLite could be compiled with -DTHREADSAFE, or you may have turned off the mutexes.
    m_sharable = true;
}
#endif

int SQLiteDatabase::authorizerFunction(void* userData, int actionCode, const char* parameter1, const char* parameter2, const char* /*databaseName*/, const char* /*trigger_or_view*/)
{
    DatabaseAuthorizer* auth = static_cast<DatabaseAuthorizer*>(userData);
    ASSERT(auth);

    auto parameter1String = String::fromLatin1(parameter1);
    auto parameter2String = String::fromLatin1(parameter2);
    switch (actionCode) {
        case SQLITE_CREATE_INDEX:
            return auth->createIndex(parameter1String, parameter2String);
        case SQLITE_CREATE_TABLE:
            return auth->createTable(parameter1String);
        case SQLITE_CREATE_TEMP_INDEX:
            return auth->createTempIndex(parameter1String, parameter2String);
        case SQLITE_CREATE_TEMP_TABLE:
            return auth->createTempTable(parameter1String);
        case SQLITE_CREATE_TEMP_TRIGGER:
            return auth->createTempTrigger(parameter1String, parameter2String);
        case SQLITE_CREATE_TEMP_VIEW:
            return auth->createTempView(parameter1String);
        case SQLITE_CREATE_TRIGGER:
            return auth->createTrigger(parameter1String, parameter2String);
        case SQLITE_CREATE_VIEW:
            return auth->createView(parameter1String);
        case SQLITE_DELETE:
            return auth->allowDelete(parameter1String);
        case SQLITE_DROP_INDEX:
            return auth->dropIndex(parameter1String, parameter2String);
        case SQLITE_DROP_TABLE:
            return auth->dropTable(parameter1String);
        case SQLITE_DROP_TEMP_INDEX:
            return auth->dropTempIndex(parameter1String, parameter2String);
        case SQLITE_DROP_TEMP_TABLE:
            return auth->dropTempTable(parameter1String);
        case SQLITE_DROP_TEMP_TRIGGER:
            return auth->dropTempTrigger(parameter1String, parameter2String);
        case SQLITE_DROP_TEMP_VIEW:
            return auth->dropTempView(parameter1String);
        case SQLITE_DROP_TRIGGER:
            return auth->dropTrigger(parameter1String, parameter2String);
        case SQLITE_DROP_VIEW:
            return auth->dropView(parameter1String);
        case SQLITE_INSERT:
            return auth->allowInsert(parameter1String);
        case SQLITE_PRAGMA:
            return auth->allowPragma(parameter1String, parameter2String);
        case SQLITE_READ:
            return auth->allowRead(parameter1String, parameter2String);
        case SQLITE_SELECT:
            return auth->allowSelect();
        case SQLITE_TRANSACTION:
            return auth->allowTransaction();
        case SQLITE_UPDATE:
            return auth->allowUpdate(parameter1String, parameter2String);
        case SQLITE_ATTACH:
            return auth->allowAttach(parameter1String);
        case SQLITE_DETACH:
            return auth->allowDetach(parameter1String);
        case SQLITE_ALTER_TABLE:
            return auth->allowAlterTable(parameter1String, parameter2String);
        case SQLITE_REINDEX:
            return auth->allowReindex(parameter1String);
        case SQLITE_ANALYZE:
            return auth->allowAnalyze(parameter1String);
        case SQLITE_CREATE_VTABLE:
            return auth->createVTable(parameter1String, parameter2String);
        case SQLITE_DROP_VTABLE:
            return auth->dropVTable(parameter1String, parameter2String);
        case SQLITE_FUNCTION:
            return auth->allowFunction(parameter2String);
        default:
            ASSERT_NOT_REACHED();
            return SQLAuthDeny;
    }
}

void SQLiteDatabase::setAuthorizer(DatabaseAuthorizer& authorizer)
{
    if (!m_db) {
        LOG_ERROR("Attempt to set an authorizer on a non-open SQL database");
        ASSERT_NOT_REACHED();
        return;
    }

    Locker locker { m_authorizerLock };

    m_authorizer = authorizer;
    
    enableAuthorizer(true);
}

void SQLiteDatabase::enableAuthorizer(bool enable)
{
    if (m_authorizer && enable)
        sqlite3_set_authorizer(m_db, SQLiteDatabase::authorizerFunction, m_authorizer.get());
    else
        sqlite3_set_authorizer(m_db, NULL, 0);
}

bool SQLiteDatabase::isAutoCommitOn() const
{
    return sqlite3_get_autocommit(m_db);
}

bool SQLiteDatabase::turnOnIncrementalAutoVacuum()
{
    auto autoVacuumModeResult = statement(CacheStatement::No, "PRAGMA auto_vacuum"_s).with([&](SQLiteStatement& statement) -> std::expected<int, int> {
        int mode = statement.columnInt(0);

        // Check if we got an error while trying to get the value of the auto_vacuum flag.
        // If we got a SQLITE_BUSY error, then there's probably another transaction in
        // progress on this database. In this case, keep the current value of the
        // auto_vacuum flag and try to set it to INCREMENTAL the next time we open this
        // database. If the error is not SQLITE_BUSY, then we probably ran into a more
        // serious problem and should return false (to log an error message).
        //
        // The call to lastError() here MUST be made immediately after the call to columnInt
        // and before reset/finalization of the PRAGMA auto_vacuum statement. This is because we
        // want to get the return value of the sqlite3_step issued by columnInt, not the
        // return value of the sqlite3_reset/sqlite3_finalize issued afterwards.
        int error = lastError();
        if (error != SQLITE_ROW)
            return makeUnexpected(error);
        return mode;
    });
    if (!autoVacuumModeResult)
        return false;

    switch (*autoVacuumModeResult) {
    case AutoVacuumIncremental:
        return true;
    case AutoVacuumFull:
        return execute(CacheStatement::No, "PRAGMA auto_vacuum = 2"_s) == SQLITE_DONE;
    case AutoVacuumNone:
    default:
        if (execute(CacheStatement::No, "PRAGMA auto_vacuum = 2"_s) != SQLITE_DONE)
            return false;
        runVacuumCommand();
        return lastError() == SQLITE_OK;
    }
}

static void destroyCollationFunction(void* arg)
{
    auto f = static_cast<Function<int(int, const void*, int, const void*)>*>(arg);
    delete f;
}

static int callCollationFunction(void* arg, int aLength, const void* a, int bLength, const void* b)
{
    auto f = static_cast<Function<int(int, const void*, int, const void*)>*>(arg);
    return (*f)(aLength, a, bLength, b);
}

void SQLiteDatabase::setCollationFunction(const String& collationName, Function<int(int, const void*, int, const void*)>&& collationFunction)
{
    auto functionObject = new Function<int(int, const void*, int, const void*)>(WTF::move(collationFunction));
    sqliteCreateCollation(m_db, makeUTF8CString(collationName), SQLITE_UTF8, functionObject, callCollationFunction, destroyCollationFunction);
}

void SQLiteDatabase::releaseMemory()
{
    if (!m_db)
        return;

    clearCachedStatements();
    sqlite3_db_release_memory(m_db);
}

static std::expected<sqlite3_stmt*, int> constructAndPrepareStatement(SQLiteDatabase& database, std::span<const char> queryIncludingNullTerminator)
{
    Locker databaseLock { database.databaseMutex() };
    LOG(SQLDatabase, "SQL - prepare - %s", queryIncludingNullTerminator.data());

    sqlite3_stmt* statement = nullptr;
    const char* tail = nullptr;

    int error = sqlitePrepare(database.sqlite3Handle(), queryIncludingNullTerminator, &statement, &tail);
    if (error != SQLITE_OK)
        LOG(SQLDatabase, "sqlite3_prepare16 failed (%i)\n%s\n%s", error, queryIncludingNullTerminator.data(), sqlite3_errmsg(database.sqlite3Handle()));

    if (tail && *tail)
        error = SQLITE_ERROR;

    if (error != SQLITE_OK) {
        sqlite3_finalize(statement);
        return makeUnexpected(error);
    }

    // When the query is an empty string, sqlite3_prepare_v2() sets the statement to nullptr and yet doesn't return an error.
    if (!statement)
        return makeUnexpected(SQLITE_ERROR);

    return statement;
}

std::unique_ptr<SQLiteStatement> SQLiteDatabase::prepareStatementSlow(StringView queryString)
{
    auto query = makeUTF8CString(queryString.trim(isUnicodeCompatibleASCIIWhitespace<char16_t>));
    auto sqlStatement = constructAndPrepareStatement(*this, byteCast<char>(query.spanIncludingNullTerminator()));
    if (!sqlStatement) {
        RELEASE_LOG_ERROR(SQLDatabase, "SQLiteDatabase::prepareStatement: Failed to prepare statement %" PUBLIC_LOG_STRING, query);
        return nullptr;
    }
    return std::unique_ptr<SQLiteStatement>(new SQLiteStatement(*this, sqlStatement.value()));
}

std::unique_ptr<SQLiteStatement> SQLiteDatabase::prepareStatementInternal(ASCIILiteral query)
{
    if (!isOpen() || query.isNull())
        return nullptr;

    auto sqlStatement = constructAndPrepareStatement(*this, query.spanIncludingNullTerminator());
    if (!sqlStatement) {
        RELEASE_LOG_ERROR(SQLDatabase, "SQLiteDatabase::prepareStatement: Failed to prepare statement %" PUBLIC_LOG_STRING, query);
        return nullptr;
    }
    return std::unique_ptr<SQLiteStatement>(new SQLiteStatement(*this, sqlStatement.value()));
}

bool SQLiteDatabase::prepareCachedStatement(ASCIILiteral query)
{
    if (!isOpen() || query.isNull())
        return false;

    if (!m_statementCache)
        m_statementCache = makeUnique<StatementCache>();

#if ASSERT_ENABLED
    auto serialAccess = m_statementCache->assertSerialAccess();
#endif

    if (m_statementCache->statements.contains(query))
        return true;

    auto statement = prepareStatementInternal(query);
    if (!statement)
        return false;

    m_statementCache->statements.add(query, WTF::move(statement));
    return true;
}

void SQLiteDatabase::clearCachedStatements()
{
    if (!m_statementCache)
        return;

#if ASSERT_ENABLED
    auto serialAccess = m_statementCache->assertSerialAccess();
#endif

    m_statementCache->statements.removeIf([](auto& entry) {
        return !entry.value->m_isInUse;
    });
}

CheckedPtr<SQLiteStatement> SQLiteDatabase::beginCachedStatement(ASCIILiteral query, std::unique_ptr<SQLiteStatement>& ownedFallback)
{
    if (!isOpen() || query.isNull())
        return nullptr;

    if (!m_statementCache)
        m_statementCache = makeUnique<StatementCache>();

#if ASSERT_ENABLED
    auto serialAccess = m_statementCache->assertSerialAccess();
#endif

    CheckedPtr<SQLiteStatement> statement;
    if (auto it = m_statementCache->statements.find(query); it != m_statementCache->statements.end()) {
        if (it->value->m_isInUse) {
            // Nested use of an active cached query: fall back to an uncached statement.
            ownedFallback = prepareStatementInternal(query);
            return ownedFallback.get();
        }
        statement = it->value.get();
    } else {
        auto prepared = prepareStatementInternal(query);
        if (!prepared)
            return nullptr;
        statement = prepared.get();
        m_statementCache->statements.add(query, WTF::move(prepared));
    }

    ASSERT(!statement->hasStartedStepping());
    statement->m_isInUse = true;
#if ASSERT_ENABLED
    m_statementCache->activeThreadID.store(currentThreadID(), std::memory_order_relaxed);
    ++m_statementCache->activeBoundStatements;
#endif
    return statement;
}

void SQLiteDatabase::endCachedStatement(CheckedPtr<SQLiteStatement>&& statement)
{
    ASSERT(statement);
    ASSERT(!statement->hasStartedStepping());
    ASSERT(statement->m_isInUse);
    if (!m_statementCache)
        return;

#if ASSERT_ENABLED
    auto serialAccess = m_statementCache->assertSerialAccess();
    ASSERT(m_statementCache->activeBoundStatements);
    if (!--m_statementCache->activeBoundStatements)
        m_statementCache->activeThreadID.store(0, std::memory_order_relaxed);
#endif

    statement->clearBindings();
    statement->m_isInUse = false;

    if (!isOpen() || sqlite3_db_handle(statement->m_statement) != m_db) {
        auto* rawStatement = statement->m_statement;
        statement = nullptr;
        m_statementCache->statements.removeIf([rawStatement](auto& entry) {
            return entry.value->m_statement == rawStatement;
        });
    }
}

int SQLiteDatabase::lastNonOKError()
{
    int error = lastError();
    return error == SQLITE_OK ? SQLITE_ERROR : error;
}

} // namespace WebCore
