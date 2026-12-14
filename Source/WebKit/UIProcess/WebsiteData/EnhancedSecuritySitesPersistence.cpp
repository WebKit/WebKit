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
#include "EnhancedSecuritySitesPersistence.h"

#include "Logging.h"
#include <WebCore/RegistrableDomain.h>
#include <WebCore/SQLiteStatement.h>
#include <wtf/Borrow.h>
#include <wtf/FileSystem.h>
#include <wtf/MainThread.h>
#include <wtf/Seconds.h>
#include <wtf/StdLibExtras.h>
#include <wtf/WallTime.h>
#include <wtf/text/MakeString.h>

#define ENHANCEDSECURITY_RELEASE_LOG(fmt, ...) RELEASE_LOG(EnhancedSecurity, "EnhancedSecuritySitesPersistence::" fmt, ##__VA_ARGS__)

namespace WebKit {

static constexpr auto sitesTableName = "sites"_s;
static constexpr auto enhancedSecurityStateIndexName = "idx_sites_enhanced_security_state"_s;

static constexpr auto createSitesTableSQL = "CREATE TABLE sites (site TEXT PRIMARY KEY NOT NULL, enhanced_security_state INT NOT NULL, last_modified REAL NOT NULL)"_s;
static constexpr auto createEnhancedSecurityStateIndexSQL = "CREATE INDEX idx_sites_enhanced_security_state ON sites(enhanced_security_state)"_s;

static constexpr Seconds enhancedSecuritySiteExpiryAge { 90 * 24 * 3600.0 };
static constexpr auto deleteExpiredDisabledSitesSQL = "DELETE FROM sites WHERE enhanced_security_state = 0 AND last_modified < ?"_s;

static constexpr auto selectAllSitesSQL = "SELECT site FROM sites"_s;

static_assert(!std::to_underlying(EnhancedSecurity::Disabled), "EnhancedSecurity::Disabled is not 0 as expected");
static constexpr auto selectEnhancedSecurityOnlySitesSQL = "SELECT site FROM sites WHERE enhanced_security_state != 0"_s;

static constexpr auto selectSpecificSiteSQL = "SELECT enhanced_security_state FROM sites WHERE site = ?"_s;
static constexpr auto deleteAllSitesSQL = "DELETE FROM sites"_s;
static constexpr auto deleteSiteSQL = "DELETE FROM sites WHERE site = ?"_s;
static constexpr auto insertSiteSQL = "INSERT OR REPLACE INTO sites (site, enhanced_security_state, last_modified) VALUES (?, ?, ?)"_s;

EnhancedSecuritySitesPersistence::EnhancedSecuritySitesPersistence(const String& databaseDirectoryPath)
{
    ASSERT(!isMainRunLoop());
    openDatabase(databaseDirectoryPath);
}

EnhancedSecuritySitesPersistence::~EnhancedSecuritySitesPersistence()
{
    assertIsCurrent(m_ownerQueue);

    if (m_sqliteDB)
        closeDatabase();
}

void EnhancedSecuritySitesPersistence::reportSQLError(ASCIILiteral method, ASCIILiteral action)
{
    RELEASE_LOG_ERROR(EnhancedSecurity, "EnhancedSecuritySitesPersistence::%" PUBLIC_LOG_STRING ": Failed to %" PUBLIC_LOG_STRING " (%d) - %" PUBLIC_LOG_STRING, method, action, m_sqliteDB->lastError(), m_sqliteDB->lastErrorMsg());
}

static String databasePath(const String& directoryPath)
{
    ASSERT(!directoryPath.isEmpty());
    return FileSystem::pathByAppendingComponent(directoryPath, "EnhancedSecuritySites.db"_s);
}

bool EnhancedSecuritySitesPersistence::openDatabase(const String& directoryPath)
{
    assertIsCurrent(m_ownerQueue);
    ASSERT(!directoryPath.isEmpty());

    FileSystem::makeAllDirectories(directoryPath);

    m_sqliteDB = makeUnique<WebCore::SQLiteDatabase>();

    CheckedPtr checkedDB = m_sqliteDB.get();

    // This database is accessed from serial queue EnhancedSecuritySitesHolder::sharedWorkQueueSingleton().
    checkedDB->disableThreadingChecks();

    auto reportErrorAndCloseDatabase = [&](ASCIILiteral action) {
        reportSQLError(__FUNCTION__, action);
        checkedDB = nullptr;
        closeDatabase();
        return false;
    };

    const auto path = databasePath(directoryPath);

    if (!checkedDB->open(path, WebCore::SQLiteDatabase::OpenMode::ReadWriteCreate, WebCore::SQLiteDatabase::OpenOptions::CanSuspendWhileLocked))
        return reportErrorAndCloseDatabase("open database"_s);

    if (!checkedDB->tableExists(sitesTableName)) {
        if (checkedDB->execute(WebCore::CacheStatement::No, createSitesTableSQL) != SQLITE_DONE)
            return reportErrorAndCloseDatabase("create `sites` table"_s);

        ENHANCEDSECURITY_RELEASE_LOG("%s: Table %" PUBLIC_LOG_STRING " created", __FUNCTION__, sitesTableName);
    }

    if (!checkedDB->indexExists(enhancedSecurityStateIndexName)) {
        if (checkedDB->execute(WebCore::CacheStatement::No, createEnhancedSecurityStateIndexSQL) != SQLITE_DONE)
            return reportErrorAndCloseDatabase("create `enhanced_security_state` index on `sites` table"_s);

        ENHANCEDSECURITY_RELEASE_LOG("%s: Index %" PUBLIC_LOG_STRING " created", __FUNCTION__, enhancedSecurityStateIndexName);
    }

    {
        bool hasLastModifiedColumn = checkedDB->statement(WebCore::CacheStatement::No, "SELECT COUNT(*) FROM pragma_table_info('sites') WHERE name = 'last_modified'"_s).executeWithResult<int>().value_or(0) > 0;

        if (!hasLastModifiedColumn) {
            if (checkedDB->execute(WebCore::CacheStatement::No, "ALTER TABLE sites ADD COLUMN last_modified REAL NOT NULL DEFAULT 0"_s) != SQLITE_DONE)
                return reportErrorAndCloseDatabase("add last_modified column"_s);
            ENHANCEDSECURITY_RELEASE_LOG("%s: Added last_modified column to sites table", __FUNCTION__);
        }
    }

    {
        auto cutoff = (WallTime::now() - enhancedSecuritySiteExpiryAge).secondsSinceEpoch().value();
        if (checkedDB->execute(WebCore::CacheStatement::No, deleteExpiredDisabledSitesSQL, cutoff) != SQLITE_DONE)
            ENHANCEDSECURITY_RELEASE_LOG("%s: Failed to delete stale disabled sites", __FUNCTION__);
        else
            ENHANCEDSECURITY_RELEASE_LOG("%s: Deleted stale disabled sites older than %g days", __FUNCTION__, enhancedSecuritySiteExpiryAge.value() / (24 * 3600));
    }

    if (!checkedDB->prepareCachedStatement(insertSiteSQL))
        return reportErrorAndCloseDatabase("prepare insert statement"_s);

    if (!checkedDB->prepareCachedStatement(selectSpecificSiteSQL))
        return reportErrorAndCloseDatabase("prepare select specific site statement"_s);

    if (!checkedDB->prepareCachedStatement(deleteSiteSQL))
        return reportErrorAndCloseDatabase("prepare delete statement"_s);

    checkedDB->turnOnIncrementalAutoVacuum();

    return true;
}

void EnhancedSecuritySitesPersistence::deleteSite(const WebCore::RegistrableDomain& site)
{
    if (!isDatabaseOpen()) {
        RELEASE_LOG_ERROR(EnhancedSecurity, "%s: Attempted operation on closed database.", __FUNCTION__);
        return;
    }

    if (protect(m_sqliteDB)->execute(deleteSiteSQL, site.string()) != SQLITE_DONE)
        reportSQLError(__FUNCTION__, "failed to delete site"_s);
}

void EnhancedSecuritySitesPersistence::deleteSites(const Vector<WebCore::RegistrableDomain>& sites)
{
    assertIsCurrent(m_ownerQueue);

    if (!isDatabaseOpen()) {
        RELEASE_LOG_ERROR(EnhancedSecurity, "%s: Attempted operation on closed database.", __FUNCTION__);
        return;
    }

    for (auto& site : borrow(sites))
        deleteSite(site);
}

void EnhancedSecuritySitesPersistence::deleteAllSites()
{
    assertIsCurrent(m_ownerQueue);

    if (!isDatabaseOpen()) {
        RELEASE_LOG_ERROR(EnhancedSecurity, "%s: Delete all attempted on closed database, trying file deletion instead.", __FUNCTION__);
        return;
    }

    if (protect(m_sqliteDB)->execute(WebCore::CacheStatement::No, deleteAllSitesSQL) != SQLITE_DONE)
        return reportSQLError(__FUNCTION__, "delete all sites"_s);
}

HashSet<WebCore::RegistrableDomain> EnhancedSecuritySitesPersistence::enhancedSecurityOnlyDomains()
{
    assertIsCurrent(m_ownerQueue);

    if (!isDatabaseOpen()) {
        RELEASE_LOG_ERROR(EnhancedSecurity, "%s: Attempted operation on closed database.", __FUNCTION__);
        return { };
    }

    auto sites = protect(m_sqliteDB)->statement(WebCore::CacheStatement::No, selectEnhancedSecurityOnlySitesSQL).with([](WebCore::SQLiteStatement& selectStatement) {
        HashSet<WebCore::RegistrableDomain> sites;
        while (selectStatement.step() == SQLITE_ROW) {
            auto site = selectStatement.columnText(0);
            sites.add(WebCore::RegistrableDomain::fromRawString(String { site }));
        }
        return sites;
    });
    if (!sites) {
        reportSQLError(__FUNCTION__, "fetch enhanced security only sites"_s);
        return { };
    }

    return WTF::move(*sites);
}

HashSet<WebCore::RegistrableDomain> EnhancedSecuritySitesPersistence::allEnhancedSecuritySites()
{
    assertIsCurrent(m_ownerQueue);

    if (!isDatabaseOpen()) {
        RELEASE_LOG_ERROR(EnhancedSecurity, "%s: Attempted operation on closed database.", __FUNCTION__);
        return { };
    }

    auto sites = protect(m_sqliteDB)->statement(WebCore::CacheStatement::No, selectAllSitesSQL).with([](WebCore::SQLiteStatement& selectStatement) {
        HashSet<WebCore::RegistrableDomain> sites;
        while (selectStatement.step() == SQLITE_ROW) {
            auto site = selectStatement.columnText(0);
            sites.add(WebCore::RegistrableDomain::fromRawString(String { site }));
        }
        return sites;
    });
    if (!sites) {
        reportSQLError(__FUNCTION__, "fetch all sites"_s);
        return { };
    }

    return WTF::move(*sites);
}

void EnhancedSecuritySitesPersistence::trackEnhancedSecurityForDomain(WebCore::RegistrableDomain&& site, EnhancedSecurity reason)
{
    assertIsCurrent(m_ownerQueue);

    if (!isDatabaseOpen()) {
        RELEASE_LOG_ERROR(EnhancedSecurity, "%s: Attempted operation on closed database.", __FUNCTION__);
        return;
    }

    auto isDisabled = protect(m_sqliteDB)->statement(selectSpecificSiteSQL, site.string()).with([](WebCore::SQLiteStatement& statement) {
        return statement.step() == SQLITE_ROW && static_cast<EnhancedSecurity>(statement.columnInt(0)) == EnhancedSecurity::Disabled;
    });
    if (!isDisabled)
        return reportSQLError(__FUNCTION__, "Failed to query specific site"_s);
    if (*isDisabled)
        return;

    auto nowSeconds = WallTime::now().secondsSinceEpoch().value();
    constexpr double secondsPerDay = 86400;
    auto now = std::floor(nowSeconds / secondsPerDay) * secondsPerDay;
    auto enhancedSecurityReason = std::to_underlying(reason);
    if (protect(m_sqliteDB)->execute(insertSiteSQL, site.string(), enhancedSecurityReason, now) != SQLITE_DONE)
        reportSQLError(__FUNCTION__, "Failed to insert or replace site"_s);
}

void EnhancedSecuritySitesPersistence::closeDatabase()
{
    assertIsCurrent(m_ownerQueue);

    if (isDatabaseOpen()) {
        ENHANCEDSECURITY_RELEASE_LOG("%s: Closing database", __FUNCTION__);
        protect(m_sqliteDB)->close();
    }

    m_sqliteDB = nullptr;
}

} // namespace WebKit

#undef ENHANCEDSECURITY_RELEASE_LOG
