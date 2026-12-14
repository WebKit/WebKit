/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "ResourceMonitorPersistence.h"

#include "Logging.h"
#include "SQLiteStatement.h"
#include <wtf/FileSystem.h>
#include <wtf/MainThread.h>
#include <wtf/Seconds.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/MakeString.h>

#if ENABLE(CONTENT_EXTENSIONS)

#define RESOURCEMONITOR_RELEASE_LOG(fmt, ...) RELEASE_LOG(ResourceMonitoring, "ResourceMonitorPersistence::" fmt, ##__VA_ARGS__)

namespace WebCore {

ResourceMonitorPersistence::ResourceMonitorPersistence()
{
    ASSERT(!isMainThread());
}

ResourceMonitorPersistence::~ResourceMonitorPersistence()
{
    assertIsCurrent(m_ownerQueue);

    if (m_sqliteDB)
        closeDatabase();
}

static constexpr auto recordTableName = "records"_s;
static constexpr auto hostIndexName = "idx_records_host"_s;
static constexpr auto accessIndexName = "idx_records_access"_s;

static constexpr auto createRecordTableSQL = "CREATE TABLE records (host TEXT NOT NULL, access REAL NOT NULL)"_s;
static constexpr auto createHostIndexSQL =  "CREATE INDEX idx_records_host ON records(host)"_s;
static constexpr auto createAccessIndexSQL = "CREATE INDEX idx_records_access ON records(access)"_s;

static constexpr auto selectAllRecordsSQL = "SELECT host,access FROM records ORDER BY access"_s;
static constexpr auto deleteAllRecordsSQL = "DELETE FROM records"_s;
static constexpr auto deleteExpiredRecordsSQL = "DELETE FROM records WHERE access < ?"_s;
static constexpr auto insertRecordSQL = "INSERT INTO records (host, access) VALUES (?, ?)"_s;

static double continuousApproximateTimeToDouble(ContinuousApproximateTime time)
{
    return time.approximate<WallTime>().secondsSinceEpoch().value();
}

static ContinuousApproximateTime doubleToContinuousApproximateTime(double timestamp)
{
    auto wallTime = WallTime::fromRawSeconds(timestamp);
    return ContinuousApproximateTime::fromWallTime(wallTime);
}

void ResourceMonitorPersistence::reportSQLError(ASCIILiteral method, ASCIILiteral action)
{
    RELEASE_LOG_ERROR(ResourceMonitoring, "ResourceMonitorPersistence::%" PUBLIC_LOG_STRING ": Failed to %" PUBLIC_LOG_STRING " (%d) - %" PUBLIC_LOG_STRING, method, action, m_sqliteDB->lastError(), m_sqliteDB->lastErrorMsg());
#if RELEASE_LOG_DISABLED
    UNUSED_PARAM(method);
    UNUSED_PARAM(action);
#endif
}

static String databasePath(const String& directoryPath)
{
    if (directoryPath.isEmpty())
        return SQLiteDatabase::inMemoryPath();
    return FileSystem::pathByAppendingComponent(directoryPath, "ResourceMonitorPersistence.db"_s);
}

bool ResourceMonitorPersistence::openDatabase(String&& directoryPath)
{
    assertIsCurrent(m_ownerQueue);

    FileSystem::makeAllDirectories(directoryPath);

    m_sqliteDB = makeUnique<SQLiteDatabase>();
    // This database is accessed from serial queue ResourceMonitorThrottlerHolder::sharedWorkQueueSingleton().
    m_sqliteDB->disableThreadingChecks();

    auto reportErrorAndCloseDatabase = [&](ASCIILiteral action) {
        reportSQLError("openDatabase"_s, action);
        closeDatabase();
        return false;
    };

    const auto path = databasePath(directoryPath);

    if (!protect(*m_sqliteDB)->open(path, SQLiteDatabase::OpenMode::ReadWriteCreate, SQLiteDatabase::OpenOptions::CanSuspendWhileLocked))
        return reportErrorAndCloseDatabase("open database"_s);

    if (!protect(*m_sqliteDB)->tableExists(recordTableName)) {
        if (protect(*m_sqliteDB)->execute(CacheStatement::No, createRecordTableSQL) != SQLITE_DONE)
            return reportErrorAndCloseDatabase("create `record` table"_s);

        RESOURCEMONITOR_RELEASE_LOG("openDatabase: Table %" PUBLIC_LOG_STRING " created", recordTableName);
    }

    if (!protect(*m_sqliteDB)->indexExists(hostIndexName)) {
        if (protect(*m_sqliteDB)->execute(CacheStatement::No, createHostIndexSQL) != SQLITE_DONE)
            return reportErrorAndCloseDatabase("create `host` index on `record` table"_s);

        RESOURCEMONITOR_RELEASE_LOG("openDatabase: Index %" PUBLIC_LOG_STRING " created", hostIndexName);
    }

    if (!protect(*m_sqliteDB)->indexExists(accessIndexName)) {
        if (protect(*m_sqliteDB)->execute(CacheStatement::No, createAccessIndexSQL) != SQLITE_DONE)
            return reportErrorAndCloseDatabase("create `access` index on `record` table"_s);

        RESOURCEMONITOR_RELEASE_LOG("openDatabase: Index %" PUBLIC_LOG_STRING " created", accessIndexName);
    }

    if (!protect(*m_sqliteDB)->prepareCachedStatement(insertRecordSQL))
        return reportErrorAndCloseDatabase("prepare insert statement"_s);

    protect(*m_sqliteDB)->turnOnIncrementalAutoVacuum();

    return true;
}

void ResourceMonitorPersistence::deleteAllRecords()
{
    assertIsCurrent(m_ownerQueue);

    if (protect(*m_sqliteDB)->execute(CacheStatement::No, deleteAllRecordsSQL) != SQLITE_DONE)
        return reportSQLError("deleteAllRecords"_s, "delete all records"_s);

    RESOURCEMONITOR_RELEASE_LOG("deleteAllRecords: Deleted all records");
}

void ResourceMonitorPersistence::deleteExpiredRecords(ContinuousApproximateTime now, Seconds duration)
{
    assertIsCurrent(m_ownerQueue);

    auto expirationTime = continuousApproximateTimeToDouble(now - duration);

    if (protect(*m_sqliteDB)->execute(CacheStatement::No, deleteExpiredRecordsSQL, expirationTime) != SQLITE_DONE)
        return reportSQLError("deleteExpiredRecords"_s, "delete expired records"_s);

    RESOURCEMONITOR_RELEASE_LOG("deleteExpiredRecords: Deleted expired records");
}

Vector<ResourceMonitorPersistence::Record> ResourceMonitorPersistence::importRecords()
{
    assertIsCurrent(m_ownerQueue);

    auto records = protect(*m_sqliteDB)->statement(CacheStatement::No, selectAllRecordsSQL).with([](SQLiteStatement& statement) {
        Vector<Record> records;
        while (statement.step() == SQLITE_ROW) {
            auto host = statement.columnText(0);
            auto access = statement.columnDouble(1);

            records.append({ host, doubleToContinuousApproximateTime(access) });
        }
        return records;
    });
    if (!records) {
        reportSQLError("importRecords"_s, "fetch records of host and access"_s);
        return { };
    }

    return WTF::move(*records);
}

void ResourceMonitorPersistence::recordAccess(const String& host, ContinuousApproximateTime time)
{
    assertIsCurrent(m_ownerQueue);

    if (!isDatabaseOpen())
        return;

    double access = continuousApproximateTimeToDouble(time);
    if (protect(*m_sqliteDB)->execute(insertRecordSQL, host, access) != SQLITE_DONE)
        RESOURCEMONITOR_RELEASE_LOG("recordAccess: Failed to insert record (%d) - %" PUBLIC_LOG_STRING, m_sqliteDB->lastError(), m_sqliteDB->lastErrorMsg());
}

void ResourceMonitorPersistence::closeDatabase()
{
    assertIsCurrent(m_ownerQueue);

    if (isDatabaseOpen()) {
        RESOURCEMONITOR_RELEASE_LOG("closeDatabase: Closing database");
        protect(*m_sqliteDB)->close();
    }

    m_sqliteDB = nullptr;
}

} // namespace WebCore

#undef RESOURCEMONITOR_RELEASE_LOG

#endif
