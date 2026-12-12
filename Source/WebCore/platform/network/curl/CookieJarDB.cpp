/*
 * Copyright (C) 2018 Sony Interactive Entertainment Inc.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 * notice, this list of conditions and the following disclaimer in the
 * documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CookieJarDB.h"
#include "CookieJar.h"

#include "CookieUtil.h"
#include "Logging.h"
#include "PublicSuffixStore.h"
#include "RegistrableDomain.h"
#include "SQLiteFileSystem.h"
#include "SQLiteTransaction.h"
#include "SameSiteInfo.h"
#include <wtf/DateMath.h>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/MonotonicTime.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>
#include <wtf/WallTime.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CookieJarDB);

// At least 50 cookies per domain (RFC6265 6.1. Limits)
#define MAX_COOKIE_PER_DOMAIN 80

static constexpr ASCIILiteral CREATE_COOKIE_TABLE_SQL =
    "CREATE TABLE IF NOT EXISTS Cookie ("
    "  name TEXT NOT NULL,"
    "  value TEXT,"
    "  domain TEXT NOT NULL,"
    "  path TEXT NOT NULL,"
    "  expires INTEGER NOT NULL,"
    "  size INTEGER NOT NULL,"
    "  session INTEGER NOT NULL,"
    "  httponly INTEGER NOT NULL DEFAULT 0,"
    "  secure INTEGER NOT NULL DEFAULT 0,"
    "  sameSite INTEGER NOT NULL DEFAULT 0,"
    "  lastupdated INTEGER NOT NULL DEFAULT CURRENT_TIMESTAMP, "
    "  UNIQUE(name, domain, path));"_s;
static constexpr ASCIILiteral CREATE_DOMAIN_INDEX_SQL = "CREATE INDEX IF NOT EXISTS domain_index ON Cookie(domain);"_s;
static constexpr ASCIILiteral CREATE_PATH_INDEX_SQL = "CREATE INDEX IF NOT EXISTS path_index ON Cookie(path);"_s;
static constexpr ASCIILiteral SELECT_ALL_DOMAINS_SQL = "SELECT DISTINCT domain FROM Cookie;"_s;
static constexpr ASCIILiteral CHECK_EXISTS_COOKIE_SQL = "SELECT domain FROM Cookie WHERE ((domain = ?) OR (domain GLOB ?));"_s;
static constexpr ASCIILiteral CHECK_EXISTS_HTTPONLY_COOKIE_SQL = "SELECT name FROM Cookie WHERE (name = ?) AND (domain = ?) AND (path = ?) AND (httponly = 1);"_s;
static constexpr ASCIILiteral SET_COOKIE_SQL =
    "INSERT OR REPLACE INTO Cookie (name, value, domain, path, expires, size, session, httponly, secure, sameSite) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);"_s;
static constexpr ASCIILiteral DELETE_COOKIE_BY_NAME_DOMAIN_PATH_SQL = "DELETE FROM Cookie WHERE name = ? AND domain = ? AND path = ?;"_s;
static constexpr ASCIILiteral DELETE_COOKIE_BY_NAME_DOMAIN_SQL = "DELETE FROM Cookie WHERE name = ? AND domain = ?;"_s;
static constexpr ASCIILiteral DELETE_ALL_SESSION_COOKIE_SQL = "DELETE FROM Cookie WHERE session = 1;"_s;
static constexpr ASCIILiteral DELETE_COOKIES_BY_DOMAIN_SQL = "DELETE FROM Cookie WHERE domain = ? ;"_s;
static constexpr ASCIILiteral DELETE_COOKIES_BY_DOMAIN_EXCEPT_HTTP_ONLY_SQL = "DELETE FROM Cookie WHERE (domain = ?) AND (httponly = 0);"_s;
static constexpr ASCIILiteral DELETE_ALL_COOKIE_SQL = "DELETE FROM Cookie;"_s;


// If the database schema is updated:
// - Increment schemaVersion
// - Add upgrade logic in verifySchemaVersion to migrate databases from the previous schema version
static constexpr int schemaVersion = 2;


CookieJarDB::CookieJarDB(const String& databasePath)
    : m_databasePath(databasePath)
{
}

CookieJarDB::~CookieJarDB()
{
    closeDatabase();
    m_database.setDidBeginCheckedPtrDeletion();
}

void CookieJarDB::open()
{
    if (!m_database.isOpen()) {
        checkDatabaseCorruptionAndRemoveIfNeeded();
        openDatabase();
    }
}

bool CookieJarDB::openDatabase()
{
    if (m_database.isOpen())
        return true;

    auto result = tryOpenDatabase();
    if (!result && result.error() != DatabaseError::Unavailable && !isOnMemory()) {
        LOG_ERROR("Cookie database is corrupt or has an invalid schema, attempting to recreate the database");
        deleteAllDatabaseFiles();
        result = tryOpenDatabase();
    }

    if (!result)
        closeDatabase();

    return result.has_value();
}

std::expected<void, CookieJarDB::DatabaseError> CookieJarDB::tryOpenDatabase()
{
    bool existsDatabaseFile = false;
    if (!isOnMemory())
        existsDatabaseFile = SQLiteFileSystem::ensureDatabaseFileExists(m_databasePath, false);

    if (!existsDatabaseFile && !isOnMemory() && !FileSystem::makeAllDirectories(FileSystem::parentPath(m_databasePath))) {
        LOG_ERROR("Unable to create the Cookie Database path %s", m_databasePath);
        return makeUnexpected(DatabaseError::Unavailable);
    }

    if (!m_database.open(m_databasePath)) {
        LOG_ERROR("Failed to open cookie database %s: %s", m_databasePath, m_database.lastErrorMsg());
        return makeUnexpected(errorForSQLiteResult(m_database.lastError()));
    }

    if (existsDatabaseFile) {
        if (auto result = checkDatabaseValidity(); !result)
            return result;
    }

    if (!isOnMemory() && !m_database.turnOnIncrementalAutoVacuum())
        LOG_ERROR("Unable to turn on incremental auto-vacuum (%d %s)", m_database.lastError(), m_database.lastErrorMsg());

    if (existsDatabaseFile) {
        if (auto result = verifySchemaVersion(); !result)
            return result;
        if (auto result = executeSQLStatement(m_database.execute(CacheStatement::No, DELETE_ALL_SESSION_COOKIE_SQL)); !result)
            return result;
    } else {
        for (auto sql : { CREATE_COOKIE_TABLE_SQL, CREATE_DOMAIN_INDEX_SQL, CREATE_PATH_INDEX_SQL }) {
            if (auto result = executeSQLStatement(m_database.execute(CacheStatement::No, sql)); !result)
                return result;
        }
        if (auto result = executeSQLStatement(m_database.executeSlow(makeString("PRAGMA user_version="_s, schemaVersion))); !result)
            return result;
    }

    m_database.setSynchronous(SQLiteDatabase::SyncNormal);

    // create prepared statements
    for (auto sql : { SET_COOKIE_SQL, CHECK_EXISTS_COOKIE_SQL, CHECK_EXISTS_HTTPONLY_COOKIE_SQL, DELETE_COOKIE_BY_NAME_DOMAIN_PATH_SQL, DELETE_COOKIE_BY_NAME_DOMAIN_SQL, DELETE_COOKIES_BY_DOMAIN_SQL, DELETE_COOKIES_BY_DOMAIN_EXCEPT_HTTP_ONLY_SQL }) {
        if (auto result = createPrepareStatement(sql); !result)
            return result;
    }

    return { };
}

void CookieJarDB::closeDatabase()
{
    if (m_database.isOpen())
        m_database.close();
}

static constexpr int primarySQLiteResultCode(int code)
{
    return code & 0xff;
}

CookieJarDB::DatabaseError CookieJarDB::errorForSQLiteResult(int code)
{
    switch (primarySQLiteResultCode(code)) {
    case SQLITE_CORRUPT:
    case SQLITE_FORMAT:
    case SQLITE_NOTADB:
        return DatabaseError::Corrupt;
    default:
        return DatabaseError::Unavailable;
    }
}

CookieJarDB::DatabaseError CookieJarDB::errorForSchemaResult(int code)
{
    if (primarySQLiteResultCode(code) == SQLITE_ERROR)
        return DatabaseError::InvalidSchema;

    return errorForSQLiteResult(code);
}

std::expected<void, CookieJarDB::DatabaseError> CookieJarDB::verifySchemaVersion()
{
    auto versionStatement = m_database.statement(CacheStatement::No, "PRAGMA user_version"_s);
    if (!versionStatement) {
        LOG_ERROR("Failed to prepare cookie database schema version query: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(versionStatement.error()));
    }
    auto versionResult = versionStatement.executeWithResult<int>();
    if (!versionResult) {
        LOG_ERROR("Failed to read cookie database schema version: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSQLiteResult(versionResult.error()));
    }
    int version = *versionResult;
    if (version == schemaVersion) {
        if (!m_database.statement(CacheStatement::No, "SELECT sameSite FROM Cookie LIMIT 0"_s)) {
            LOG_ERROR("Failed to verify cookie database schema: %s", m_database.lastErrorMsg());
            return makeUnexpected(errorForSchemaResult(m_database.lastError()));
        }
        return { };
    }
    if (version == 1) {
        SQLiteTransaction transaction(m_database);
        transaction.begin();
        if (!transaction.inProgress())
            return makeUnexpected(errorForSQLiteResult(m_database.lastError()));

        if (auto result = executeSQLStatement(m_database.execute(CacheStatement::No, "ALTER TABLE Cookie ADD COLUMN sameSite INTEGER NOT NULL DEFAULT 0"_s)); !result)
            return result;

        // Update version
        if (auto result = executeSQLStatement(m_database.executeSlow(makeString("PRAGMA user_version="_s, schemaVersion))); !result)
            return result;
        transaction.commit();
        if (transaction.inProgress()) {
            LOG_ERROR("Failed to commit cookie database schema migration");
            return makeUnexpected(errorForSQLiteResult(m_database.lastError()));
        }
    } else {
        LOG_ERROR("Unsupported cookie database version: %d", version);
        return makeUnexpected(DatabaseError::InvalidSchema);
    }
    return { };
}

String CookieJarDB::getCorruptionMarkerPath() const
{
    ASSERT(!isOnMemory());

    return makeString(m_databasePath, "-corrupted"_s);
}

void CookieJarDB::flagDatabaseCorruption()
{
    if (isOnMemory())
        return;

    auto handle = FileSystem::openFile(getCorruptionMarkerPath(), FileSystem::FileOpenMode::Truncate);
}

bool CookieJarDB::checkDatabaseCorruptionAndRemoveIfNeeded()
{
    if (!isOnMemory() && FileSystem::fileExists(getCorruptionMarkerPath())) {
        LOG_ERROR("Detected cookie database corruption, attempting to recreate the database");
        deleteAllDatabaseFiles();
        return true;
    }

    return false;
}

bool CookieJarDB::checkSQLiteReturnCode(int code)
{
    if (!m_detectedDatabaseCorruption && errorForSQLiteResult(code) == DatabaseError::Corrupt) {
        flagDatabaseCorruption();
        m_detectedDatabaseCorruption = true;
    }
    code = primarySQLiteResultCode(code);
    return code == SQLITE_OK || code == SQLITE_DONE || code == SQLITE_ROW;
}

std::expected<void, CookieJarDB::DatabaseError> CookieJarDB::checkDatabaseValidity()
{
    ASSERT(m_database.isOpen());

    if (!m_database.statement(CacheStatement::No, "SELECT name, value, domain, path, expires, size, session, httponly, secure, lastupdated FROM Cookie LIMIT 0"_s)) {
        LOG_ERROR("Failed to verify cookie database schema: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(m_database.lastError()));
    }

    auto checkResult = m_database.statement(CacheStatement::No, "PRAGMA quick_check;"_s).with([](SQLiteStatement& integrity) -> std::expected<String, DatabaseError> {
        int resultCode = integrity.step();
        if (resultCode != SQLITE_ROW) {
            LOG_ERROR("Integrity quick_check step returned %d", resultCode);
            return makeUnexpected(errorForSQLiteResult(resultCode));
        }

        int columns = integrity.columnCount();
        if (columns != 1) {
            LOG_ERROR("Received %i columns performing integrity check, should be 1", columns);
            return makeUnexpected(DatabaseError::Corrupt);
        }

        return integrity.columnText(0);
    });
    if (!checkResult) {
        LOG_ERROR("Failed to execute database integrity check");
        return makeUnexpected(errorForSchemaResult(checkResult.error()));
    }
    if (!checkResult->has_value())
        return makeUnexpected(checkResult->error());

    String resultText = **checkResult;

    if (resultText != "ok"_s) {
        LOG_ERROR("Cookie database integrity check failed - %s", resultText);
        return makeUnexpected(DatabaseError::Corrupt);
    }

    return { };
}

void CookieJarDB::deleteAllDatabaseFiles()
{
    closeDatabase();
    m_detectedDatabaseCorruption = false;
    if (isOnMemory())
        return;

    FileSystem::deleteFile(m_databasePath);
    FileSystem::deleteFile(getCorruptionMarkerPath());
    FileSystem::deleteFile(makeString(m_databasePath, "-shm"_s));
    FileSystem::deleteFile(makeString(m_databasePath, "-wal"_s));
}

bool CookieJarDB::isEnabled() const
{
    if (m_databasePath.isEmpty())
        return false;

    return (m_acceptPolicy == CookieAcceptPolicy::Always || m_acceptPolicy == CookieAcceptPolicy::OnlyFromMainDocumentDomain || m_acceptPolicy == CookieAcceptPolicy::ExclusivelyFromMainDocumentDomain);
}

bool CookieJarDB::checkCookieAcceptPolicy(const URL& firstParty, const URL& url)
{
    if (m_acceptPolicy == CookieAcceptPolicy::Always)
        return true;

    // See https://bugs.webkit.org/show_bug.cgi?id=193458#c0
    if (m_acceptPolicy != CookieAcceptPolicy::OnlyFromMainDocumentDomain && m_acceptPolicy != CookieAcceptPolicy::ExclusivelyFromMainDocumentDomain)
        return false;

    if (firstParty.host() == url.host())
        return true;

    if (RegistrableDomain(firstParty).matches(url))
        return true;

    // third-party resources can read or write cookies if they have pre-existing cookies.
    if (m_acceptPolicy == CookieAcceptPolicy::OnlyFromMainDocumentDomain && hasCookies(url))
        return true;

    return false;
}

bool CookieJarDB::hasCookies(const URL& url)
{
    String host = url.host().convertToASCIILowercase();
    if (host.isEmpty())
        return false;

    if (PublicSuffixStore::singleton().isPublicSuffix(host))
        return false;

    RegistrableDomain registrableDomain { url };
    auto hasRow = [&] {
        if (CookieUtil::isIPAddress(host) || !host.contains('.') || registrableDomain.isEmpty()) {
            return m_database.statement(CHECK_EXISTS_COOKIE_SQL, host, nullptr).with([](SQLiteStatement& statement) {
                return statement.step() == SQLITE_ROW;
            });
        }
        return m_database.statement(CHECK_EXISTS_COOKIE_SQL, registrableDomain.string(), makeString("*."_s, registrableDomain.string())).with([](SQLiteStatement& statement) {
            return statement.step() == SQLITE_ROW;
        });
    }();
    return hasRow.value_or(false);
}

std::optional<Vector<Cookie>> CookieJarDB::searchCookies(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& requestUrl, const std::optional<bool>& httpOnly, const std::optional<bool>& secure, const std::optional<bool>& session)
{
    if (!isEnabled() || !m_database.isOpen())
        return std::nullopt;

    String requestHost = requestUrl.host().convertToASCIILowercase();
    if (requestHost.isEmpty())
        return std::nullopt;

    if (!checkCookieAcceptPolicy(firstParty, requestUrl))
        return std::nullopt;

    String requestPath = requestUrl.path().toString();
    if (requestPath.isEmpty())
        requestPath = "/"_s;

    RegistrableDomain registrableDomain { requestUrl };

    auto results = m_database.statement(
        "SELECT name, value, domain, path, expires, httponly, secure, session, sameSite FROM Cookie WHERE "
        "(NOT ((session = 0) AND (expires < ?)))"
        "AND (httponly = COALESCE(NULLIF(?, -1), httponly)) "
        "AND (secure = COALESCE(NULLIF(?, -1), secure)) "
        "AND (session = COALESCE(NULLIF(?, -1), session)) "
        "AND ((domain = ?) OR (domain GLOB ?)) "
        "ORDER BY length(path) DESC, lastupdated"_s,
        WallTime::now().secondsSinceEpoch().milliseconds(),
        httpOnly ? *httpOnly : -1,
        secure ? *secure : -1,
        session ? *session : -1,
        requestHost,
        (CookieUtil::isIPAddress(requestHost) || !requestHost.contains('.') || registrableDomain.isEmpty()) ? std::optional<String> { } : std::optional<String> { makeString("*."_s, registrableDomain.string()) }).with([&](SQLiteStatement& pstmt) {
            Vector<Cookie> results;

            while (pstmt.step() == SQLITE_ROW) {
                if (results.size() > MAX_COOKIE_PER_DOMAIN)
                    break;

                String cookieName = pstmt.columnText(0);
                String cookieValue = pstmt.columnText(1);
                String cookieDomain = pstmt.columnText(2).convertToASCIILowercase();
                String cookiePath = pstmt.columnText(3);
                double cookieExpires = (double)pstmt.columnInt64(4);
                bool cookieHttpOnly = (pstmt.columnInt(5) == 1);
                bool cookieSecure = (pstmt.columnInt(6) == 1);
                bool cookieSession = (pstmt.columnInt(7) == 1);
                auto cookieSameSite = static_cast<Cookie::SameSitePolicy>(pstmt.columnInt(8));

                if (!sameSiteInfo.isSameSite) {
                    if (cookieSameSite == Cookie::SameSitePolicy::Strict)
                        continue;
                    if (cookieSameSite == Cookie::SameSitePolicy::Lax && (!sameSiteInfo.isTopSite || !sameSiteInfo.isSafeHTTPMethod))
                        continue;
                }

                if (!CookieUtil::domainMatch(cookieDomain, requestHost))
                    continue;

                // https://tools.ietf.org/html/rfc6265#section-5.1.4 "Paths and Path-Match"
                bool isPathMatched = cookiePath == requestPath
                    || (requestPath.startsWith(cookiePath) && cookiePath.endsWith('/'))
                    || (requestPath.startsWith(cookiePath) && (requestPath.codeUnitAt(cookiePath.length()) == '/'));

                if (!isPathMatched)
                    continue;

                Cookie cookie;
                cookie.name = cookieName;
                cookie.value = cookieValue;
                cookie.domain = cookieDomain;
                cookie.path = cookiePath;
                if (cookieExpires)
                    cookie.expires = cookieExpires;
                cookie.httpOnly = cookieHttpOnly;
                cookie.secure = cookieSecure;
                cookie.session = cookieSession;
                cookie.sameSite = cookieSameSite;
                results.append(WTF::move(cookie));
            }

            return results;
        });
    if (!results)
        return std::nullopt;

    return WTF::move(*results);
}

Vector<Cookie> CookieJarDB::getAllCookies()
{
    if (!isEnabled() || !m_database.isOpen())
        return { };

    return m_database.statement(CacheStatement::No, "SELECT name, value, domain, path, expires, httponly, secure, session, sameSite FROM Cookie"_s).with([](SQLiteStatement& pstmt) {
        Vector<Cookie> result;
        while (pstmt.step() == SQLITE_ROW) {
            Cookie cookie;
            cookie.name = pstmt.columnText(0);
            cookie.value = pstmt.columnText(1);
            cookie.domain = pstmt.columnText(2).convertToASCIILowercase();
            cookie.path = pstmt.columnText(3);
            double cookieExpires = (double)pstmt.columnInt64(4);
            if (cookieExpires)
                cookie.expires = cookieExpires;
            cookie.httpOnly = (pstmt.columnInt(5) == 1);
            cookie.secure = (pstmt.columnInt(6) == 1);
            cookie.session = (pstmt.columnInt(7) == 1);
            cookie.sameSite = static_cast<Cookie::SameSitePolicy>(pstmt.columnInt(8));
            result.append(WTF::move(cookie));
        }
        return result;
    }).value_or(Vector<Cookie> { });
}

bool CookieJarDB::hasHttpOnlyCookie(const String& name, const String& domain, const String& path)
{
    auto hasRow = m_database.statement(CHECK_EXISTS_HTTPONLY_COOKIE_SQL, name, domain, path).with([](SQLiteStatement& statement) {
        return statement.step() == SQLITE_ROW;
    });
    return hasRow.value_or(false);
}

static bool checkSecureCookie(const Cookie& cookie)
{
    if (cookie.name.startsWith("__Secure-"_s) && !cookie.secure)
        return false;

    // Cookies for __Host must have the Secure attribute, path explicitly set to "/", and no domain attribute
    if (cookie.name.startsWith("__Host-"_s) && (!cookie.secure || cookie.path != "/"_s || !cookie.domain.isEmpty()))
        return false;

    return true;
}

bool CookieJarDB::canAcceptCookie(const Cookie& cookie, const URL& firstParty, const URL& url, CookieJarDB::Source source)
{
    if (PublicSuffixStore::singleton().isPublicSuffix(cookie.domain))
        return false;

    bool fromJavaScript = source == CookieJarDB::Source::Script;
    if (fromJavaScript && (cookie.httpOnly || hasHttpOnlyCookie(cookie.name, cookie.domain, cookie.path)))
        return false;

    if (!CookieUtil::domainMatch(cookie.domain, url.host().convertToASCIILowercase()))
        return false;

    if (!checkCookieAcceptPolicy(firstParty, url))
        return false;

    return true;
}

bool CookieJarDB::setCookie(const Cookie& cookie)
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    auto expires = cookie.expires.value_or(0.0);
    if (!cookie.session && MonotonicTime::fromRawSeconds(expires / msPerSecond) <= MonotonicTime::now())
        return deleteCookieInternal(cookie.name, cookie.domain, cookie.path);

    // FIXME: We should have some eviction policy when a domain goes over MAX_COOKIE_PER_DOMAIN
    int result = m_database.execute(
        SET_COOKIE_SQL,
        cookie.name,
        cookie.value,
        cookie.domain,
        cookie.path,
        cookie.session ? int64_t { 0 } : static_cast<int64_t>(expires),
        static_cast<int>(cookie.value.length()),
        cookie.session ? 1 : 0,
        cookie.httpOnly ? 1 : 0,
        cookie.secure ? 1 : 0,
        static_cast<int>(cookie.sameSite));
    return checkSQLiteReturnCode(result);
}

bool CookieJarDB::setCookie(const URL& firstParty, const URL& url, const String& body, CookieJarDB::Source source, std::optional<Seconds> cappedLifetime)
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    if (url.isEmpty() || body.isEmpty())
        return false;

    auto cookie = CookieUtil::parseCookieHeader(body);
    if (!cookie || (cookie->name.isEmpty() && cookie->value.isEmpty()))
        return false;

    if (!checkSecureCookie(*cookie))
        return false;

    if (cookie->domain.isEmpty())
        cookie->domain = url.host().convertToASCIILowercase();

    if (cookie->path.isEmpty())
        cookie->path = CookieUtil::defaultPathForURL(url);

    if (!canAcceptCookie(*cookie, firstParty, url, source))
        return false;

    if (cappedLifetime && cookie->expires) {
        ASSERT(*cappedLifetime >= 0_s);
        auto cappedExpires = WallTime::now() + *cappedLifetime;
        if (cappedExpires < WallTime::fromRawSeconds(*cookie->expires / msPerSecond))
            cookie->expires = cappedExpires.secondsSinceEpoch().milliseconds();
    }

    return setCookie(*cookie);
}

HashSet<String> CookieJarDB::allDomains()
{
    return m_database.statement(CacheStatement::No, SELECT_ALL_DOMAINS_SQL).with([](SQLiteStatement& statement) {
        HashSet<String> domains;
        while (statement.step() == SQLITE_ROW) {
            auto domain = statement.columnText(0);
            domains.add(domain);
        }
        return domains;
    }).value_or(HashSet<String> { });
}

bool CookieJarDB::deleteCookie(const String& url, const String& name)
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    String urlCopied = String(url);
    if (urlCopied.startsWith('.'))
        urlCopied = urlCopied.substring(1);

    URL urlObj({ }, urlCopied);
    if (urlObj.isValid()) {
        String hostStr(urlObj.host().toString());
        String pathStr(urlObj.path().toString());
        return deleteCookieInternal(name, hostStr, pathStr);
    }

    return false;
}

bool CookieJarDB::deleteCookieInternal(const String& name, const String& domain, const String& path)
{
    int result = path.isEmpty()
        ? m_database.execute(DELETE_COOKIE_BY_NAME_DOMAIN_SQL, name, domain)
        : m_database.execute(DELETE_COOKIE_BY_NAME_DOMAIN_PATH_SQL, name, domain, path);
    return checkSQLiteReturnCode(result);
}

bool CookieJarDB::deleteCookies(const String&)
{
    // NOT IMPLEMENTED
    // TODO: this function will be called if application calls WKCookieManagerDeleteCookiesForHostname() in WKCookieManager.h.
    return false;
}

bool CookieJarDB::deleteCookiesForHostname(const String& hostname, IncludeHttpOnlyCookies includeHttpOnlyCookies)
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    int result = m_database.execute(includeHttpOnlyCookies == IncludeHttpOnlyCookies::Yes ? DELETE_COOKIES_BY_DOMAIN_SQL : DELETE_COOKIES_BY_DOMAIN_EXCEPT_HTTP_ONLY_SQL, hostname);
    return checkSQLiteReturnCode(result);
}

bool CookieJarDB::deleteAllCookies()
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    return executeSQLStatement(m_database.execute(CacheStatement::No, DELETE_ALL_COOKIE_SQL)).has_value();
}

std::expected<void, CookieJarDB::DatabaseError> CookieJarDB::createPrepareStatement(ASCIILiteral sql)
{
    if (!m_database.prepareCachedStatement(sql)) {
        int error = m_database.lastError();
        checkSQLiteReturnCode(error);
        LOG_ERROR("Failed to prepare cookie database statement: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(error));
    }
    return { };
}

std::expected<void, CookieJarDB::DatabaseError> CookieJarDB::executeSQLStatement(int ret)
{
    if (!checkSQLiteReturnCode(ret)) {
        LOG_ERROR("Failed to execute SQL error: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(ret));
    }

    return { };
}

} // namespace WebCore
