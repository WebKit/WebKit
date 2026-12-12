/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/SQLValue.h>
#include <WebCore/SQLiteDatabase.h>
#include <expected>
#include <optional>
#include <span>
#include <type_traits>
#include <wtf/CheckedRef.h>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/Nonmovable.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

struct sqlite3_stmt;

namespace WebCore {

class SQLiteStatement : public CanMakeThreadSafeCheckedPtr<SQLiteStatement> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(SQLiteStatement, WEBCORE_EXPORT);
    WTF_MAKE_NONCOPYABLE(SQLiteStatement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SQLiteStatement);
public:
    WEBCORE_EXPORT ~SQLiteStatement();
    SQLiteStatement(SQLiteStatement&&) = delete;

    WEBCORE_EXPORT int bindBlob(int index, std::span<const uint8_t>);
    WEBCORE_EXPORT int bindBlob(int index, const String&);
    WEBCORE_EXPORT int bindText(int index, StringView);
    WEBCORE_EXPORT int bindInt(int index, int);
    WEBCORE_EXPORT int bindInt64(int index, int64_t);
    WEBCORE_EXPORT int bindDouble(int index, double);
    WEBCORE_EXPORT int bindNull(int index);
    WEBCORE_EXPORT int bindValue(int index, const SQLValue&);
    WEBCORE_EXPORT unsigned bindParameterCount() const;

    WEBCORE_EXPORT int step();
    WEBCORE_EXPORT int reset();
    WEBCORE_EXPORT void clearBindings();
    
    // Returns true if step() returns SQLITE_DONE, false otherwise.
    WEBCORE_EXPORT bool executeCommand();

    // Returns the number of columns in the current result row, or 0 if
    // step() has not been called or did not return SQLITE_ROW.
    int columnCount();

    bool isReadOnly();
    
    WEBCORE_EXPORT bool isColumnDeclaredAsBlob(int col);
    String columnName(int col);
    WEBCORE_EXPORT SQLValue columnValue(int col);
    WEBCORE_EXPORT String columnText(int col);
    WEBCORE_EXPORT double columnDouble(int col);
    WEBCORE_EXPORT int columnInt(int col);
    WEBCORE_EXPORT int64_t columnInt64(int col);
    WEBCORE_EXPORT String columnBlobAsString(int col);
    WEBCORE_EXPORT Vector<uint8_t> columnBlob(int col);

    // The returned Span stays valid until the next step() / reset() or destruction of the statement.
    std::span<const uint8_t> columnBlobAsSpan(int col) LIFETIME_BOUND;

    SQLiteDatabase& database() { return m_database.get(); }
    
private:
    friend class SQLiteDatabase;
    SQLiteStatement(SQLiteDatabase&, sqlite3_stmt*);

    // Returns true if the prepared statement has been stepped at least once using step() but has neither run to completion (returned SQLITE_DONE from step()) nor been reset().
    bool hasStartedStepping() const;

    const CheckedRef<SQLiteDatabase> m_database;
    sqlite3_stmt* m_statement;
    bool m_isInUse { false };
};

enum class CacheStatement : bool { No, Yes };

class [[nodiscard]] SQLiteBoundStatement final {
    WTF_MAKE_NONCOPYABLE(SQLiteBoundStatement);
    WTF_MAKE_NONMOVABLE(SQLiteBoundStatement);
    WTF_FORBID_HEAP_ALLOCATION;
public:
    template<typename T>
    struct IsExpectedInt : std::false_type { };
    template<typename T>
    struct IsExpectedInt<std::expected<T, int>> : std::true_type { };

    template<typename Functor>
    using WithStatementResult = std::conditional_t<
        IsExpectedInt<std::invoke_result_t<Functor, SQLiteStatement&>>::value,
        std::invoke_result_t<Functor, SQLiteStatement&>,
        std::expected<std::invoke_result_t<Functor, SQLiteStatement&>, int>
    >;

    WEBCORE_EXPORT ~SQLiteBoundStatement();

    explicit operator bool() const { return m_statement && m_error == SQLITE_OK; }

    // Returns SQLITE_OK if prepare and bind succeeded, or the SQLite error code otherwise.
    int error() const { return m_error; }

    // Executes the statement and resets it. Returns the SQLite result code (e.g. SQLITE_DONE).
    WEBCORE_EXPORT int execute();

    // Executes the statement and resets it. Expects a single result row and extracts it via
    // sqlite3_column_<T>(colIndex), or returns the SQLite result code on error (e.g.
    // SQLITE_DONE if no row).
    template<typename T>
    std::expected<T, int> executeWithResult(unsigned colIndex = 0) = delete;

    // Executes the statement with a lambda taking SQLiteStatement&, then resets the statement.
    // Returns the lambda's result, or a SQLite result code if prepare or bind failed. Example:
    //
    //   auto rows = db.statement("SELECT a, b FROM T WHERE c = ?"_s, c).with([](SQLiteStatement& stmt) {
    //       Vector<int> out;
    //       while (stmt.step() == SQLITE_ROW)
    //           out.append(stmt.columnInt(0));
    //       return out;
    //   });
    template<typename Functor>
    WithStatementResult<Functor> with(NOESCAPE Functor&&);

private:
    friend class SQLiteDatabase;

    WEBCORE_EXPORT SQLiteBoundStatement(SQLiteDatabase&, CacheStatement, ASCIILiteral query);

    template<typename... Args>
    SQLiteBoundStatement(SQLiteDatabase& database, CacheStatement cacheStatement, ASCIILiteral query, Args&&... args)
        : SQLiteBoundStatement(database, cacheStatement, query)
    {
        if (m_error == SQLITE_OK)
            bindParameters(std::forward<Args>(args)...);
    }

    template<typename... Args> void bindParameters(Args&&...);
    template<typename T, typename... Args> int bindParametersImpl(int index, const T& first, Args&&...);
    template<typename T> int bindParameter(int index, const std::optional<T>&);
    template<typename T> int bindParameter(int index, const T&);

    const CheckedRef<SQLiteDatabase> m_database;
    std::unique_ptr<SQLiteStatement> m_ownedStatement;
    CheckedPtr<SQLiteStatement> m_statement;
    int m_error { SQLITE_OK };
};

template<> WEBCORE_EXPORT std::expected<int, int> SQLiteBoundStatement::executeWithResult<int>(unsigned colIndex);
template<> WEBCORE_EXPORT std::expected<int64_t, int> SQLiteBoundStatement::executeWithResult<int64_t>(unsigned colIndex);
template<> WEBCORE_EXPORT std::expected<double, int> SQLiteBoundStatement::executeWithResult<double>(unsigned colIndex);
template<> WEBCORE_EXPORT std::expected<String, int> SQLiteBoundStatement::executeWithResult<String>(unsigned colIndex);
template<> WEBCORE_EXPORT std::expected<Vector<uint8_t>, int> SQLiteBoundStatement::executeWithResult<Vector<uint8_t>>(unsigned colIndex);

template<typename Functor>
auto SQLiteBoundStatement::with(NOESCAPE Functor&& functor) -> WithStatementResult<Functor>
{
    if (m_error != SQLITE_OK)
        return makeUnexpected(m_error);

    ASSERT(m_statement);
    CheckedRef statement = *m_statement;
    auto resetOnExit = makeScopeExit([statement] {
        statement->reset();
    });

    using InvokeResult = std::invoke_result_t<Functor, SQLiteStatement&>;
    if constexpr (std::is_void_v<InvokeResult>) {
        functor(statement.get());
        return { };
    } else
        return functor(statement.get());
}

template<typename... Args>
inline void SQLiteBoundStatement::bindParameters(Args&&... args)
{
    if constexpr (sizeof...(Args)) {
        ASSERT(m_statement);
        ASSERT(sizeof...(Args) == CheckedRef { *m_statement }->bindParameterCount());
        m_error = bindParametersImpl(1, std::forward<Args>(args)...);
    }
}

template<typename T, typename... Args>
inline int SQLiteBoundStatement::bindParametersImpl(int index, const T& first, Args&&... args)
{
    int result = bindParameter(index, first);
    if (result != SQLITE_OK)
        return result;
    if constexpr (sizeof...(Args))
        return bindParametersImpl(index + 1, std::forward<Args>(args)...);
    return SQLITE_OK;
}

template<typename T>
inline int SQLiteBoundStatement::bindParameter(int index, const std::optional<T>& value)
{
    if (!value) {
        ASSERT(m_statement);
        return CheckedRef { *m_statement }->bindNull(index);
    }
    return bindParameter(index, *value);
}

template<typename T>
inline int SQLiteBoundStatement::bindParameter(int index, const T& value)
{
    ASSERT(m_statement);
    CheckedRef statement = *m_statement;
    using Decayed = std::decay_t<T>;
    if constexpr (std::is_same_v<Decayed, std::nullptr_t>)
        return statement->bindNull(index);
    else if constexpr (std::is_same_v<Decayed, SQLiteUTF16Blob>)
        return statement->bindBlob(index, value.value);
    else if constexpr (std::is_convertible_v<const T&, std::span<const uint8_t>>)
        return statement->bindBlob(index, value);
    else if constexpr (std::is_convertible_v<const T&, StringView>)
        return statement->bindText(index, value);
    else if constexpr (std::is_floating_point_v<Decayed>)
        return statement->bindDouble(index, value);
    else if constexpr (std::is_same_v<Decayed, SQLValue>)
        return statement->bindValue(index, value);
    else if constexpr (std::is_integral_v<Decayed>)
        return statement->bindInt64(index, static_cast<int64_t>(value));
    else
        static_assert(false, "Unsupported SQLiteStatement bind parameter type");
}

template<typename... BindArgs>
inline SQLiteBoundStatement SQLiteDatabase::statement(ASCIILiteral query, BindArgs&&... args) LIFETIME_BOUND
{
    return statement(CacheStatement::Yes, query, std::forward<BindArgs>(args)...);
}

template<typename... BindArgs>
inline SQLiteBoundStatement SQLiteDatabase::statement(CacheStatement cacheStatement, ASCIILiteral query, BindArgs&&... args) LIFETIME_BOUND
{
    return SQLiteBoundStatement { *this, cacheStatement, query, std::forward<BindArgs>(args)... };
}

template<typename... BindArgs>
inline int SQLiteDatabase::execute(ASCIILiteral query, BindArgs&&... args)
{
    return execute(CacheStatement::Yes, query, std::forward<BindArgs>(args)...);
}

template<typename... BindArgs>
inline int SQLiteDatabase::execute(CacheStatement cacheStatement, ASCIILiteral query, BindArgs&&... args)
{
    auto bound = statement(cacheStatement, query, std::forward<BindArgs>(args)...);
    if constexpr (!sizeof...(BindArgs))
        ASSERT(!bound || !CheckedRef { *bound.m_statement }->bindParameterCount());
    return bound.execute();
}

} // namespace WebCore
