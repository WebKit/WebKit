/*
 * Copyright (C) 2006-2021 Apple Inc. All rights reserved.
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
#include "SQLiteStatement.h"

#include "Logging.h"
#include "SQLValue.h"
#include "SQLiteDatabaseTracker.h"
#include "SQLiteExtras.h"
#include <sqlite3.h>
#include <wtf/Assertions.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringView.h>

// SQLite 3.6.16 makes sqlite3_prepare_v2 automatically retry preparing the statement
// once if the database scheme has changed. We rely on this behavior.
#if SQLITE_VERSION_NUMBER < 3006016
#error SQLite version 3.6.16 or newer is required
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SQLiteStatement);

SQLiteStatement::SQLiteStatement(SQLiteDatabase& db, sqlite3_stmt* statement)
    : m_database(db)
    , m_statement(statement)
{
    ASSERT(statement);
    m_database->incrementStatementCount();
}

SQLiteStatement::~SQLiteStatement()
{
    sqlite3_finalize(m_statement);
    m_database->decrementStatementCount();
}

int SQLiteStatement::step()
{
    Locker databaseLock { m_database->databaseMutex() };

    // If we're not within a transaction and we call sqlite3_step(), SQLite will implicitly create a transaction for us.
    // In such case, we should bump our transaction count to reflect that.
    std::optional<SQLiteTransactionInProgressAutoCounter> transactionCounter;
    if (!m_database->transactionInProgress() && !isReadOnly())
        transactionCounter.emplace();

    int error = sqlite3_step(m_statement);
    if (error != SQLITE_DONE && error != SQLITE_ROW)
        LOG(SQLDatabase, "sqlite3_step failed (%i)\nError - %s", error, sqlite3_errmsg(m_database->sqlite3Handle()));

    return error;
}

int SQLiteStatement::reset()
{
    return sqlite3_reset(m_statement);
}

void SQLiteStatement::clearBindings()
{
    sqlite3_clear_bindings(m_statement);
}

bool SQLiteStatement::executeCommand()
{
    return step() == SQLITE_DONE;
}

int SQLiteStatement::bindBlob(int index, std::span<const uint8_t> blob)
{
    ASSERT(index > 0);
    ASSERT(static_cast<unsigned>(index) <= bindParameterCount());
    ASSERT(blob.data() || !blob.size());

    return sqliteBindBlob(m_statement, index, blob);
}

int SQLiteStatement::bindBlob(int index, const String& text)
{
    // String::characters() returns 0 for the empty string, which SQLite
    // treats as a null, so we supply a non-null pointer for that case.
    auto upconvertedCharacters = StringView(text).upconvertedCharacters();
    char16_t anyCharacter = 0;
    std::span<const char16_t> characters;
    if (text.isEmpty() && !text.isNull())
        characters = unsafeMakeSpan(&anyCharacter, 0);
    else
        characters = upconvertedCharacters.span();

    return bindBlob(index, spanReinterpretCast<const uint8_t>(characters));
}

int SQLiteStatement::bindText(int index, StringView text)
{
    ASSERT(index > 0);
    ASSERT(static_cast<unsigned>(index) <= bindParameterCount());

    // Fast path when the input text is all ASCII.
    if (text.is8Bit() && text.containsOnlyASCII()) {
        auto characters = spanReinterpretCast<const char>(text.span8());
        return sqliteBindText(m_statement, index, characters.empty() ? ""_span : characters);
    }
    return sqliteBindText(m_statement, index, makeUTF8CString(text));
}

int SQLiteStatement::bindInt(int index, int integer)
{
    ASSERT(index > 0);
    ASSERT(static_cast<unsigned>(index) <= bindParameterCount());

    return sqlite3_bind_int(m_statement, index, integer);
}

int SQLiteStatement::bindInt64(int index, int64_t integer)
{
    ASSERT(index > 0);
    ASSERT(static_cast<unsigned>(index) <= bindParameterCount());

    return sqlite3_bind_int64(m_statement, index, integer);
}

int SQLiteStatement::bindDouble(int index, double number)
{
    ASSERT(index > 0);
    ASSERT(static_cast<unsigned>(index) <= bindParameterCount());

    return sqlite3_bind_double(m_statement, index, number);
}

int SQLiteStatement::bindNull(int index)
{
    ASSERT(index > 0);
    ASSERT(static_cast<unsigned>(index) <= bindParameterCount());

    return sqlite3_bind_null(m_statement, index);
}

int SQLiteStatement::bindValue(int index, const SQLValue& value)
{
    return WTF::switchOn(value,
        [&] (const std::nullptr_t&) { return bindNull(index); },
        [&] (const String& string) { return bindText(index, string); },
        [&] (double number) { return bindDouble(index, number); }
    );
}

unsigned SQLiteStatement::bindParameterCount() const
{
    return sqlite3_bind_parameter_count(m_statement);
}

int SQLiteStatement::columnCount()
{
    return sqlite3_data_count(m_statement);
}

bool SQLiteStatement::isColumnDeclaredAsBlob(int col)
{
    ASSERT(col >= 0);
    return equalLettersIgnoringASCIICase(StringView::fromLatin1(sqlite3_column_decltype(m_statement, col)), "blob"_s);
}

String SQLiteStatement::columnName(int col)
{
    ASSERT(col >= 0);
    return sqliteColumnName(m_statement, col);
}

SQLValue SQLiteStatement::columnValue(int col)
{
    ASSERT(col >= 0);
    if (!hasStartedStepping() && step() != SQLITE_ROW)
        return nullptr;
    if (columnCount() <= col)
        return nullptr;

    // SQLite is typed per value. optional column types are
    // "(mostly) ignored"
    sqlite3_value* value = sqlite3_column_value(m_statement, col);
    switch (sqlite3_value_type(value)) {
    case SQLITE_INTEGER: // SQLValue and JS don't represent integers, so use FLOAT -case
    case SQLITE_FLOAT:
        return sqlite3_value_double(value);
    case SQLITE_BLOB: // SQLValue and JS don't represent blobs, so use TEXT -case
    case SQLITE_TEXT:
        return sqliteValueText(value);
    case SQLITE_NULL:
        return nullptr;
    default:
        break;
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

String SQLiteStatement::columnText(int col)
{
    ASSERT(col >= 0);
    if (!hasStartedStepping() && step() != SQLITE_ROW)
        return String();
    if (columnCount() <= col)
        return String();
    return sqliteColumnText(m_statement, col);
}
    
double SQLiteStatement::columnDouble(int col)
{
    ASSERT(col >= 0);
    if (!hasStartedStepping() && step() != SQLITE_ROW)
        return 0.0;
    if (columnCount() <= col)
        return 0.0;
    return sqlite3_column_double(m_statement, col);
}

int SQLiteStatement::columnInt(int col)
{
    ASSERT(col >= 0);
    if (!hasStartedStepping() && step() != SQLITE_ROW)
        return 0;
    if (columnCount() <= col)
        return 0;
    return sqlite3_column_int(m_statement, col);
}

int64_t SQLiteStatement::columnInt64(int col)
{
    ASSERT(col >= 0);
    if (!hasStartedStepping() && step() != SQLITE_ROW)
        return 0;
    if (columnCount() <= col)
        return 0;
    return sqlite3_column_int64(m_statement, col);
}

String SQLiteStatement::columnBlobAsString(int col)
{
    ASSERT(col >= 0);

    if (!hasStartedStepping() && step() != SQLITE_ROW)
        return String();

    if (columnCount() <= col)
        return String();

    auto blob = sqliteColumnBlob<char16_t>(m_statement, col);
    if (!blob.data())
        return emptyString();
    return StringImpl::create8BitIfPossible(blob);
}

Vector<uint8_t> SQLiteStatement::columnBlob(int col)
{
    return { columnBlobAsSpan(col) };
}

std::span<const uint8_t> SQLiteStatement::columnBlobAsSpan(int col) LIFETIME_BOUND
{
    ASSERT(col >= 0);

    if (!hasStartedStepping() && step() != SQLITE_ROW)
        return { };

    if (columnCount() <= col)
        return { };

    return sqliteColumnBlob(m_statement, col);
}

bool SQLiteStatement::hasStartedStepping() const
{
    return sqlite3_stmt_busy(m_statement);
}

bool SQLiteStatement::isReadOnly()
{
    return sqlite3_stmt_readonly(m_statement);
}

SQLiteBoundStatement::SQLiteBoundStatement(SQLiteDatabase& database, CacheStatement cacheStatement, ASCIILiteral query)
    : m_database(database)
{
    if (cacheStatement == CacheStatement::Yes)
        m_statement = m_database->beginCachedStatement(query, m_ownedStatement);
    else {
        m_ownedStatement = m_database->prepareStatementInternal(query);
        m_statement = m_ownedStatement.get();
    }

    if (!m_statement)
        m_error = m_database->lastNonOKError();
}

SQLiteBoundStatement::~SQLiteBoundStatement()
{
    if (m_ownedStatement) {
        m_statement = nullptr;
        m_ownedStatement = nullptr;
        return;
    }
    if (m_statement)
        m_database->endCachedStatement(WTF::move(m_statement));
}

int SQLiteBoundStatement::execute()
{
    if (m_error != SQLITE_OK)
        return m_error;

    ASSERT(m_statement);
    CheckedRef statement = *m_statement;
    auto resetOnExit = makeScopeExit([statement] {
        statement->reset();
    });
    return statement->step();
}

template<typename Accessor>
static auto executeSingleRow(SQLiteBoundStatement& bound, unsigned colIndex, NOESCAPE Accessor&& accessor)
{
    using ResultType = std::invoke_result_t<Accessor, SQLiteStatement&, int>;
    return bound.with([colIndex, &accessor](SQLiteStatement& statement) -> std::expected<ResultType, int> {
        int result = statement.step();
        if (result != SQLITE_ROW)
            return makeUnexpected(result);
        return accessor(statement, static_cast<int>(colIndex));
    });
}

template<> std::expected<int, int> SQLiteBoundStatement::executeWithResult<int>(unsigned colIndex)
{
    return executeSingleRow(*this, colIndex, [](SQLiteStatement& statement, int column) {
        return statement.columnInt(column);
    });
}

template<> std::expected<int64_t, int> SQLiteBoundStatement::executeWithResult<int64_t>(unsigned colIndex)
{
    return executeSingleRow(*this, colIndex, [](SQLiteStatement& statement, int column) {
        return statement.columnInt64(column);
    });
}

template<> std::expected<double, int> SQLiteBoundStatement::executeWithResult<double>(unsigned colIndex)
{
    return executeSingleRow(*this, colIndex, [](SQLiteStatement& statement, int column) {
        return statement.columnDouble(column);
    });
}

template<> std::expected<String, int> SQLiteBoundStatement::executeWithResult<String>(unsigned colIndex)
{
    return executeSingleRow(*this, colIndex, [](SQLiteStatement& statement, int column) {
        return statement.columnText(column);
    });
}

template<> std::expected<Vector<uint8_t>, int> SQLiteBoundStatement::executeWithResult<Vector<uint8_t>>(unsigned colIndex)
{
    return executeSingleRow(*this, colIndex, [](SQLiteStatement& statement, int column) {
        return statement.columnBlob(column);
    });
}

} // namespace WebCore
