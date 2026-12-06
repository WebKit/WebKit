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

#define CREATE_COOKIE_TABLE_SQL \
    "CREATE TABLE IF NOT EXISTS Cookie ("\
    "  name TEXT NOT NULL,"\
    "  value TEXT,"\
    "  domain TEXT NOT NULL,"\
    "  path TEXT NOT NULL,"\
    "  expires INTEGER NOT NULL,"\
    "  size INTEGER NOT NULL,"\
    "  session INTEGER NOT NULL,"\
    "  httponly INTEGER NOT NULL DEFAULT 0,"\
    "  secure INTEGER NOT NULL DEFAULT 0,"\
    "  sameSite INTEGER NOT NULL DEFAULT 0,"\
    "  lastupdated INTEGER NOT NULL DEFAULT CURRENT_TIMESTAMP, "\
    "  UNIQUE(name, domain, path));"_s
#define CREATE_DOMAIN_INDEX_SQL \
    "CREATE INDEX IF NOT EXISTS domain_index ON Cookie(domain);"_s
#define CREATE_PATH_INDEX_SQL \
    "CREATE INDEX IF NOT EXISTS path_index ON Cookie(path);"_s
#define SELECT_ALL_DOMAINS_SQL \
    "SELECT DISTINCT domain FROM Cookie;"_s
#define CHECK_EXISTS_COOKIE_SQL \
    "SELECT domain FROM Cookie WHERE ((domain = ?) OR (domain GLOB ?));"_s
#define CHECK_EXISTS_HTTPONLY_COOKIE_SQL \
    "SELECT name FROM Cookie WHERE (name = ?) AND (domain = ?) AND (path = ?) AND (httponly = 1);"_s
#define SET_COOKIE_SQL \
    "INSERT OR REPLACE INTO Cookie (name, value, domain, path, expires, size, session, httponly, secure, sameSite) "\
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);"_s
#define DELETE_COOKIE_BY_NAME_DOMAIN_PATH_SQL \
    "DELETE FROM Cookie WHERE name = ? AND domain = ? AND path = ?;"_s
#define DELETE_COOKIE_BY_NAME_DOMAIN_SQL \
    "DELETE FROM Cookie WHERE name = ? AND domain = ?;"_s
#define DELETE_ALL_SESSION_COOKIE_SQL \
    "DELETE FROM Cookie WHERE session = 1;"_s
#define DELETE_COOKIES_BY_DOMAIN_SQL \
    "DELETE FROM Cookie WHERE domain = ? ;"_s
#define DELETE_COOKIES_BY_DOMAIN_EXCEPT_HTTP_ONLY_SQL \
    "DELETE FROM Cookie WHERE (domain = ?) AND (httponly = 0);"_s
#define DELETE_ALL_COOKIE_SQL \
    "DELETE FROM Cookie;"_s


// If the database schema is updated:
// - Increment schemaVersion
// - Add upgrade logic in verifySchemaVersion to migrate databases from the previous schema version
static constexpr int schemaVersion = 2;


CookieJarDB::CookieJarDB(StringImpl* databasePath)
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
        LOG_ERROR("Unable to create the Cookie Database path %s", makeUTF8CString(m_databasePath));
        return makeUnexpected(DatabaseError::Unavailable);
    }

    if (!m_database.open(m_databasePath)) {
        LOG_ERROR("Failed to open cookie database %s: %s", makeUTF8CString(m_databasePath), m_database.lastErrorMsg());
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
        if (auto result = executeSQLStatement(m_database.prepareStatement(DELETE_ALL_SESSION_COOKIE_SQL)); !result)
            return result;
    } else {
        for (auto sql : { CREATE_COOKIE_TABLE_SQL, CREATE_DOMAIN_INDEX_SQL, CREATE_PATH_INDEX_SQL }) {
            if (auto result = executeSQLStatement(m_database.prepareStatement(sql)); !result)
                return result;
        }
        if (auto result = executeSQLStatement(m_database.prepareStatementSlow(makeString("PRAGMA user_version="_s, schemaVersion))); !result)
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
    if (m_database.isOpen()) {
        m_statements.clear();
        m_database.close();
    }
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
    auto statement = m_database.prepareStatement("PRAGMA user_version"_s);
    if (!statement) {
        LOG_ERROR("Failed to prepare cookie database schema version query: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(m_database.lastError()));
    }
    int resultCode = statement->step();
    if (resultCode != SQLITE_ROW) {
        LOG_ERROR("Failed to read cookie database schema version: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSQLiteResult(resultCode));
    }
    int version = statement->columnInt(0);
    statement = nullptr;
    if (version == schemaVersion) {
        if (!m_database.prepareStatement("SELECT sameSite FROM Cookie LIMIT 0"_s)) {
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

        if (auto result = executeSQLStatement(m_database.prepareStatement("ALTER TABLE Cookie ADD COLUMN sameSite INTEGER NOT NULL DEFAULT 0"_s)); !result)
            return result;

        // Update version
        if (auto result = executeSQLStatement(m_database.prepareStatementSlow(makeString("PRAGMA user_version="_s, schemaVersion))); !result)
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

RefPtr<StringImpl> CookieJarDB::getCorruptionMarkerPath() const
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

    if (!m_database.prepareStatement("SELECT name, value, domain, path, expires, size, session, httponly, secure, lastupdated FROM Cookie LIMIT 0"_s)) {
        LOG_ERROR("Failed to verify cookie database schema: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(m_database.lastError()));
    }

    auto integrity = m_database.prepareStatement("PRAGMA quick_check;"_s);
    if (!integrity) {
        LOG_ERROR("Failed to execute database integrity check");
        return makeUnexpected(errorForSchemaResult(m_database.lastError()));
    }

    int resultCode = integrity->step();
    if (resultCode != SQLITE_ROW) {
        LOG_ERROR("Integrity quick_check step returned %d", resultCode);
        return makeUnexpected(errorForSQLiteResult(resultCode));
    }

    int columns = integrity->columnCount();
    if (columns != 1) {
        LOG_ERROR("Received %i columns performing integrity check, should be 1", columns);
        return makeUnexpected(DatabaseError::Corrupt);
    }

    RefPtr<StringImpl> resultText = integrity->columnText(0);

    if (!equal(resultText, "ok"_s)) {
        LOG_ERROR("Cookie database integrity check failed - %s", makeUTF8CString(resultText));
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
    if (isEmpty(m_databasePath))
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
    RefPtr<StringImpl> host = url.host().convertToASCIILowercase();
    if (isEmpty(host))
        return false;

    if (PublicSuffixStore::singleton().isPublicSuffix(host))
        return false;

    RegistrableDomain registrableDomain { url };
    auto& statement = preparedStatement(CHECK_EXISTS_COOKIE_SQL);

    if (CookieUtil::isIPAddress(host) || !contains(host, '.') || registrableDomain.isEmpty()) {
        statement.bindText(1, host);
        statement.bindNull(2);
    } else {
        statement.bindText(1, registrableDomain.string());
        statement.bindText(2, makeString("*."_s, registrableDomain.string()));
    }

    return statement.step() == SQLITE_ROW;
}

std::optional<Vector<Cookie>> CookieJarDB::searchCookies(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& requestUrl, const std::optional<bool>& httpOnly, const std::optional<bool>& secure, const std::optional<bool>& session)
{
    if (!isEnabled() || !m_database.isOpen())
        return std::nullopt;

    RefPtr<StringImpl> requestHost = requestUrl.host().convertToASCIILowercase();
    if (isEmpty(requestHost))
        return std::nullopt;

    if (!checkCookieAcceptPolicy(firstParty, requestUrl))
        return std::nullopt;

    RefPtr<StringImpl> requestPath = requestUrl.path().toString();
    if (isEmpty(requestPath))
        requestPath = "/"_s;

    RegistrableDomain registrableDomain { requestUrl };

    auto pstmt = m_database.prepareStatement("SELECT name, value, domain, path, expires, httponly, secure, session, sameSite FROM Cookie WHERE "\
        "(NOT ((session = 0) AND (expires < ?)))"
        "AND (httponly = COALESCE(NULLIF(?, -1), httponly)) "\
        "AND (secure = COALESCE(NULLIF(?, -1), secure)) "\
        "AND (session = COALESCE(NULLIF(?, -1), session)) "\
        "AND ((domain = ?) OR (domain GLOB ?)) "\
        "ORDER BY length(path) DESC, lastupdated"_s);
    if (!pstmt)
        return std::nullopt;

    pstmt->bindInt64(1, WallTime::now().secondsSinceEpoch().milliseconds());
    pstmt->bindInt(2, httpOnly ? *httpOnly : -1);
    pstmt->bindInt(3, secure ? *secure : -1);
    pstmt->bindInt(4, session ? *session : -1);
    pstmt->bindText(5, requestHost);

    if (CookieUtil::isIPAddress(requestHost) || !contains(requestHost, '.') || registrableDomain.isEmpty())
        pstmt->bindNull(6);
    else
        pstmt->bindText(6, makeString("*."_s, registrableDomain.string()));

    Vector<Cookie> results;

    while (pstmt->step() == SQLITE_ROW) {

        if (results.size() > MAX_COOKIE_PER_DOMAIN)
            break;

        RefPtr<StringImpl> cookieName = pstmt->columnText(0);
        RefPtr<StringImpl> cookieValue = pstmt->columnText(1);
        RefPtr<StringImpl> cookieDomain = convertToASCIILowercase(pstmt->columnText(2));
        RefPtr<StringImpl> cookiePath = pstmt->columnText(3);
        double cookieExpires = (double)pstmt->columnInt64(4);
        bool cookieHttpOnly = (pstmt->columnInt(5) == 1);
        bool cookieSecure = (pstmt->columnInt(6) == 1);
        bool cookieSession = (pstmt->columnInt(7) == 1);
        auto cookieSameSite = static_cast<Cookie::SameSitePolicy>(pstmt->columnInt(8));

        if (!sameSiteInfo.isSameSite) {
            if (cookieSameSite == Cookie::SameSitePolicy::Strict)
                continue;
            if (cookieSameSite == Cookie::SameSitePolicy::Lax && (!sameSiteInfo.isTopSite || !sameSiteInfo.isSafeHTTPMethod))
                continue;
        }

        if (!CookieUtil::domainMatch(cookieDomain, requestHost))
            continue;

        // https://tools.ietf.org/html/rfc6265#section-5.1.4 "Paths and Path-Match"
        bool isPathMatched = equal(cookiePath, requestPath)
            || (startsWith(requestPath, cookiePath) && endsWith(cookiePath, '/'))
            || (startsWith(requestPath, cookiePath) && (codeUnitAt(requestPath, length(cookiePath)) == '/'));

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
}

Vector<Cookie> CookieJarDB::getAllCookies()
{
    Vector<Cookie> result;
    if (!isEnabled() || !m_database.isOpen())
        return result;

    auto pstmt = m_database.prepareStatement("SELECT name, value, domain, path, expires, httponly, secure, session, sameSite FROM Cookie"_s);
    if (!pstmt)
        return result;

    while (pstmt->step() == SQLITE_ROW) {
        Cookie cookie;
        cookie.name = pstmt->columnText(0);
        cookie.value = pstmt->columnText(1);
        cookie.domain = convertToASCIILowercase(pstmt->columnText(2));
        cookie.path = pstmt->columnText(3);
        double cookieExpires = (double)pstmt->columnInt64(4);
        if (cookieExpires)
            cookie.expires = cookieExpires;
        cookie.httpOnly = (pstmt->columnInt(5) == 1);
        cookie.secure = (pstmt->columnInt(6) == 1);
        cookie.session = (pstmt->columnInt(7) == 1);
        cookie.sameSite = static_cast<Cookie::SameSitePolicy>(pstmt->columnInt(8));
        result.append(WTF::move(cookie));
    }
    return result;
}

bool CookieJarDB::hasHttpOnlyCookie(StringImpl* name, StringImpl* domain, StringImpl* path)
{
    auto& statement = preparedStatement(CHECK_EXISTS_HTTPONLY_COOKIE_SQL);

    statement.bindText(1, name);
    statement.bindText(2, domain);
    statement.bindText(3, path);

    return statement.step() == SQLITE_ROW;
}

static bool checkSecureCookie(const Cookie& cookie)
{
    if (startsWith(cookie.name, "__Secure-"_s) && !cookie.secure)
        return false;

    // Cookies for __Host must have the Secure attribute, path explicitly set to "/", and no domain attribute
    if (startsWith(cookie.name, "__Host-"_s) && (!cookie.secure || !equal(cookie.path, "/"_s) || !isEmpty(cookie.domain)))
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

    auto& statement = preparedStatement(SET_COOKIE_SQL);

    // FIXME: We should have some eviction policy when a domain goes over MAX_COOKIE_PER_DOMAIN
    statement.bindText(1, cookie.name);
    statement.bindText(2, cookie.value);
    statement.bindText(3, cookie.domain);
    statement.bindText(4, cookie.path);
    statement.bindInt64(5, cookie.session ? 0 : static_cast<int64_t>(expires));
    statement.bindInt(6, length(cookie.value));
    statement.bindInt(7, cookie.session ? 1 : 0);
    statement.bindInt(8, cookie.httpOnly ? 1 : 0);
    statement.bindInt(9, cookie.secure ? 1 : 0);
    statement.bindInt(10, static_cast<int>(cookie.sameSite));
    return checkSQLiteReturnCode(statement.step());
}

bool CookieJarDB::setCookie(const URL& firstParty, const URL& url, StringImpl* body, CookieJarDB::Source source, std::optional<Seconds> cappedLifetime)
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    if (url.isEmpty() || isEmpty(body))
        return false;

    auto cookie = CookieUtil::parseCookieHeader(body);
    if (!cookie || (isEmpty(cookie->name) && isEmpty(cookie->value)))
        return false;

    if (!checkSecureCookie(*cookie))
        return false;

    if (isEmpty(cookie->domain))
        cookie->domain = url.host().convertToASCIILowercase();

    if (isEmpty(cookie->path))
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

HashSet<RefPtr<StringImpl>> CookieJarDB::allDomains()
{
    auto statement = m_database.prepareStatement(SELECT_ALL_DOMAINS_SQL);
    if (!statement)
        return { };

    HashSet<RefPtr<StringImpl>> domains;
    while (statement->step() == SQLITE_ROW) {
        auto domain = statement->columnText(0);
        domains.add(domain);
    }
    return domains;
}

bool CookieJarDB::deleteCookie(StringImpl* url, StringImpl* name)
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    RefPtr<StringImpl> urlCopied = url;
    if (startsWith(urlCopied, '.'))
        urlCopied = substring(urlCopied, 1);

    URL urlObj({ }, urlCopied);
    if (urlObj.isValid()) {
        RefPtr<StringImpl> hostStr(urlObj.host().toString());
        RefPtr<StringImpl> pathStr(urlObj.path().toString());
        return deleteCookieInternal(name, hostStr, pathStr);
    }

    return false;
}

bool CookieJarDB::deleteCookieInternal(StringImpl* name, StringImpl* domain, StringImpl* path)
{
    auto& statement = preparedStatement(isEmpty(path) ? DELETE_COOKIE_BY_NAME_DOMAIN_SQL : DELETE_COOKIE_BY_NAME_DOMAIN_PATH_SQL);
    statement.bindText(1, name);
    statement.bindText(2, domain);
    if (!isEmpty(path))
        statement.bindText(3, path);
    return checkSQLiteReturnCode(statement.step());
}

bool CookieJarDB::deleteCookies(StringImpl*)
{
    // NOT IMPLEMENTED
    // TODO: this function will be called if application calls WKCookieManagerDeleteCookiesForHostname() in WKCookieManager.h.
    return false;
}

bool CookieJarDB::deleteCookiesForHostname(StringImpl* hostname, IncludeHttpOnlyCookies includeHttpOnlyCookies)
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    auto& statement = preparedStatement(includeHttpOnlyCookies == IncludeHttpOnlyCookies::Yes ? DELETE_COOKIES_BY_DOMAIN_SQL : DELETE_COOKIES_BY_DOMAIN_EXCEPT_HTTP_ONLY_SQL);
    statement.bindText(1, hostname);
    return checkSQLiteReturnCode(statement.step());
}

bool CookieJarDB::deleteAllCookies()
{
    if (!isEnabled() || !m_database.isOpen())
        return false;

    return executeSQLStatement(m_database.prepareStatement(DELETE_ALL_COOKIE_SQL)).has_value();
}

std::expected<void, CookieJarDB::DatabaseError> CookieJarDB::createPrepareStatement(ASCIILiteral sql)
{
    auto statement = m_database.prepareStatement(sql);
    if (!statement) {
        int error = m_database.lastError();
        checkSQLiteReturnCode(error);
        LOG_ERROR("Failed to prepare cookie database statement: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(error));
    }
    m_statements.add(sql, WTF::move(statement));
    return { };
}

SQLiteStatement& CookieJarDB::preparedStatement(ASCIILiteral sql)
{
    const auto& statement = m_statements.get(sql);
    ASSERT(statement);
    statement->reset();
    return *statement;
}

std::expected<void, CookieJarDB::DatabaseError> CookieJarDB::executeSQLStatement(std::unique_ptr<SQLiteStatement>&& statement)
{
    if (!statement) {
        int error = m_database.lastError();
        checkSQLiteReturnCode(error);
        LOG_ERROR("Failed to prepare sql statement with error: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(error));
    }

    int ret = statement->step();
    if (!checkSQLiteReturnCode(ret)) {
        LOG_ERROR("Failed to execute SQL error: %s", m_database.lastErrorMsg());
        return makeUnexpected(errorForSchemaResult(ret));
    }

    return { };
}

} // namespace WebCore
