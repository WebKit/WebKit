/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <WebCore/SQLiteDatabase.h>
#include <WebCore/SQLiteFileSystem.h>
#include <WebCore/SQLiteStatement.h>
#include <wtf/FileSystem.h>
#include <wtf/Scope.h>
#include <wtf/Vector.h>
#include <wtf/text/MakeString.h>

namespace TestWebKitAPI {

TEST(SQLiteDatabase, ExecuteAndBindParameterTypes)
{
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    ASSERT_TRUE(database->open(WebCore::SQLiteDatabase::inMemoryPath()));
    ASSERT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "CREATE TABLE Items (id INTEGER PRIMARY KEY, name TEXT, score REAL, raw BLOB, blobString BLOB, opt TEXT, nullValue TEXT)"_s));

    Vector<uint8_t> rawBlob { 1, 2, 3, 4 };
    String blobText = "utf16-blob"_s;
    std::optional<String> presentOpt = "present"_s;
    std::optional<String> emptyOpt;

    constexpr auto insertQuery = "INSERT INTO Items VALUES (?, ?, ?, ?, ?, ?, ?)"_s;
    EXPECT_EQ(SQLITE_DONE, database->execute(insertQuery, 1, "first"_s, 3.5, rawBlob, WebCore::SQLiteUTF16Blob { blobText }, presentOpt, nullptr));
    EXPECT_EQ(SQLITE_DONE, database->execute(insertQuery, 2, "second"_s, 7.25, std::span<const uint8_t> { rawBlob }, WebCore::SQLiteUTF16Blob { emptyString() }, emptyOpt, nullptr));

    constexpr auto selectQuery = "SELECT name, score, raw, blobString, opt, nullValue FROM Items WHERE id = ?"_s;
    auto row1 = database->statement(selectQuery, 1).with([&](WebCore::SQLiteStatement& statement) -> std::expected<String, int> {
        int stepResult = statement.step();
        if (stepResult != SQLITE_ROW)
            return makeUnexpected(stepResult);
        EXPECT_EQ("first"_s, statement.columnText(0));
        EXPECT_DOUBLE_EQ(3.5, statement.columnDouble(1));
        EXPECT_EQ(rawBlob, statement.columnBlob(2));
        EXPECT_EQ("utf16-blob"_s, statement.columnBlobAsString(3));
        EXPECT_EQ("present"_s, statement.columnText(4));
        EXPECT_TRUE(statement.columnText(5).isNull());
        EXPECT_TRUE(std::holds_alternative<std::nullptr_t>(statement.columnValue(5)));
        return statement.columnText(0);
    });
    ASSERT_TRUE(row1.has_value());
    EXPECT_EQ("first"_s, *row1);

    auto nothingIsNull = database->statement("SELECT nullValue IS NULL FROM Items WHERE id = ?"_s, 1).executeWithResult<int>();
    ASSERT_TRUE(nothingIsNull.has_value());
    EXPECT_EQ(1, *nothingIsNull);

    auto nameViaHelper = database->statement("SELECT name, score FROM Items WHERE id = ?"_s, 1).executeWithResult<String>();
    ASSERT_TRUE(nameViaHelper.has_value());
    EXPECT_EQ("first"_s, *nameViaHelper);

    auto scoreViaHelper = database->statement("SELECT name, score FROM Items WHERE id = ?"_s, 1).executeWithResult<double>(1);
    ASSERT_TRUE(scoreViaHelper.has_value());
    EXPECT_DOUBLE_EQ(3.5, *scoreViaHelper);

    auto blobViaHelper = database->statement("SELECT raw FROM Items WHERE id = ?"_s, 1).executeWithResult<Vector<uint8_t>>();
    ASSERT_TRUE(blobViaHelper.has_value());
    EXPECT_EQ(rawBlob, *blobViaHelper);

    auto missingViaHelper = database->statement("SELECT id FROM Items WHERE id = ?"_s, 999).executeWithResult<int64_t>();
    ASSERT_FALSE(missingViaHelper.has_value());
    EXPECT_EQ(SQLITE_DONE, missingViaHelper.error());

    auto row2 = database->statement(selectQuery, 2).with([](WebCore::SQLiteStatement& statement) {
        EXPECT_EQ(SQLITE_ROW, statement.step());
        EXPECT_EQ("second"_s, statement.columnText(0));
        EXPECT_DOUBLE_EQ(7.25, statement.columnDouble(1));
        EXPECT_EQ(emptyString(), statement.columnBlobAsString(3));
        EXPECT_TRUE(statement.columnText(4).isNull());
        EXPECT_TRUE(statement.columnText(5).isNull());
    });
    EXPECT_TRUE(row2.has_value());

    auto missing = database->statement(selectQuery, 999).with([](WebCore::SQLiteStatement& statement) -> std::expected<String, int> {
        int stepResult = statement.step();
        if (stepResult == SQLITE_ROW)
            return statement.columnText(0);
        return makeUnexpected(stepResult);
    });
    ASSERT_FALSE(missing.has_value());
    EXPECT_EQ(SQLITE_DONE, missing.error());

    database->clearCachedStatements();
    database->close();
}

TEST(SQLiteDatabase, BoundStatementEagerBindingAndReuse)
{
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    ASSERT_TRUE(database->open(WebCore::SQLiteDatabase::inMemoryPath()));
    ASSERT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "CREATE TABLE Events (label TEXT, payload BLOB)"_s));

    String label = makeString("event-"_s, 1);
    Vector<uint8_t> payload { 10, 20, 30 };

    {
        auto insert = database->statement("INSERT INTO Events (label, payload) VALUES (?, ?)"_s, label, payload);
        ASSERT_TRUE(static_cast<bool>(insert));

        // Mutate the originals after construction to verify eager SQLITE_TRANSIENT binding.
        label = "mutated"_s;
        payload = { 99 };

        EXPECT_EQ(SQLITE_DONE, insert.execute());
        EXPECT_EQ(SQLITE_DONE, insert.execute());
    }

    {
        auto count = database->statement("SELECT COUNT(*), payload FROM Events WHERE label = ?"_s, "event-1"_s);
        ASSERT_TRUE(static_cast<bool>(count));

        auto readCount = [&](WebCore::SQLiteStatement& statement) {
            EXPECT_EQ(SQLITE_ROW, statement.step());
            EXPECT_EQ((Vector<uint8_t> { 10, 20, 30 }), statement.columnBlob(1));
            return statement.columnInt(0);
        };

        auto firstRun = count.with(readCount);
        ASSERT_TRUE(firstRun.has_value());
        EXPECT_EQ(2, *firstRun);

        auto secondRun = count.with(readCount);
        ASSERT_TRUE(secondRun.has_value());
        EXPECT_EQ(2, *secondRun);

        auto thirdRun = count.executeWithResult<int>(0);
        ASSERT_TRUE(thirdRun.has_value());
        EXPECT_EQ(2, *thirdRun);

        auto fourthRun = count.executeWithResult<Vector<uint8_t>>(1);
        ASSERT_TRUE(fourthRun.has_value());
        EXPECT_EQ((Vector<uint8_t> { 10, 20, 30 }), *fourthRun);
    }

    EXPECT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "DELETE FROM Events WHERE label = ?"_s, "event-1"_s));
    auto remaining = database->statement(WebCore::CacheStatement::No, "SELECT COUNT(*) FROM Events"_s).with([](WebCore::SQLiteStatement& statement) {
        EXPECT_EQ(SQLITE_ROW, statement.step());
        return statement.columnInt(0);
    });
    ASSERT_TRUE(remaining.has_value());
    EXPECT_EQ(0, *remaining);

    database->close();
}

TEST(SQLiteDatabase, PrepareAndInvalidQueryError)
{
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    ASSERT_TRUE(database->open(WebCore::SQLiteDatabase::inMemoryPath()));
    ASSERT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "CREATE TABLE T (x INTEGER)"_s));

    EXPECT_TRUE(database->prepareCachedStatement("INSERT INTO T VALUES (?)"_s));
    EXPECT_FALSE(database->prepareCachedStatement("SELECT * FROM NonExistentTable"_s));

    auto result = database->statement("SELECT * FROM NonExistentTable"_s).with([](WebCore::SQLiteStatement&) {
        ADD_FAILURE();
        return 0;
    });
    ASSERT_FALSE(result.has_value());
    EXPECT_NE(SQLITE_OK, result.error());

    auto uncachedResult = database->statement(WebCore::CacheStatement::No, "SELECT * FROM NonExistentTable"_s).with([](WebCore::SQLiteStatement&) {
        ADD_FAILURE();
        return 0;
    });
    ASSERT_FALSE(uncachedResult.has_value());
    EXPECT_NE(SQLITE_OK, uncachedResult.error());

    EXPECT_NE(SQLITE_DONE, database->execute("DELETE FROM NonExistentTable WHERE x = ?"_s, 1));
    EXPECT_NE(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "DELETE FROM NonExistentTable WHERE x = ?"_s, 1));
    EXPECT_NE(SQLITE_OK, database->executeSlow(""_s));
    EXPECT_NE(SQLITE_OK, database->executeSlow("SELECT 1; SELECT 2;"_s));

    database->releaseMemory();
    database->close();
}

TEST(SQLiteDatabase, NestedCachedStatementFallsBackToUncached)
{
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    ASSERT_TRUE(database->open(WebCore::SQLiteDatabase::inMemoryPath()));
    ASSERT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "CREATE TABLE Tree (id INTEGER PRIMARY KEY, parent INTEGER)"_s));
    ASSERT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "INSERT INTO Tree VALUES (1, 0), (2, 1), (3, 1), (4, 2)"_s));

    constexpr auto childrenQuery = "SELECT id FROM Tree WHERE parent = ? ORDER BY id"_s;
    Vector<int> visited;
    auto walk = [&](auto& self, int parent) -> void {
        auto result = database->statement(childrenQuery, parent).with([&](WebCore::SQLiteStatement& statement) {
            while (statement.step() == SQLITE_ROW) {
                int child = statement.columnInt(0);
                visited.append(child);
                self(self, child);
            }
        });
        EXPECT_TRUE(result.has_value());
    };
    walk(walk, 0);

    EXPECT_EQ((Vector<int> { 1, 2, 4, 3 }), visited);
    database->close();
}

TEST(SQLiteDatabase, ClearCachedStatementsWhileBoundStatementIsAlive)
{
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    ASSERT_TRUE(database->open(WebCore::SQLiteDatabase::inMemoryPath()));
    ASSERT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "CREATE TABLE Items (id INTEGER PRIMARY KEY)"_s));
    ASSERT_EQ(SQLITE_DONE, database->execute("INSERT INTO Items VALUES (?)"_s, 1));
    ASSERT_EQ(SQLITE_DONE, database->execute("INSERT INTO Items VALUES (?)"_s, 2));

    constexpr auto selectQuery = "SELECT id FROM Items ORDER BY id"_s;
    Vector<int> ids;
    auto result = database->statement(selectQuery).with([&](WebCore::SQLiteStatement& statement) {
        ASSERT_EQ(SQLITE_ROW, statement.step());
        ids.append(statement.columnInt(0));

        database->clearCachedStatements();

        // Outer statement remains valid after clearing the cache.
        ASSERT_EQ(SQLITE_ROW, statement.step());
        ids.append(statement.columnInt(0));
    });
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ((Vector<int> { 1, 2 }), ids);

    // Subsequent queries re-populate the cache cleanly.
    auto count = database->statement("SELECT COUNT(*) FROM Items"_s).with([](WebCore::SQLiteStatement& statement) {
        EXPECT_EQ(SQLITE_ROW, statement.step());
        return statement.columnInt(0);
    });
    ASSERT_TRUE(count.has_value());
    EXPECT_EQ(2, *count);

    database->close();
}

TEST(SQLiteDatabase, EarlyReturnResetsStatementAndAllowsWALCheckpoint)
{
    auto path = FileSystem::createTemporaryFile("SQLiteDatabaseWAL"_s, ".sqlite3"_s);
    ASSERT_FALSE(path.isEmpty());
    auto cleanup = makeScopeExit([&] {
        WebCore::SQLiteFileSystem::deleteDatabaseFile(path);
    });

    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    ASSERT_TRUE(database->open(path));
    ASSERT_EQ(SQLITE_DONE, database->execute(WebCore::CacheStatement::No, "CREATE TABLE Items (key TEXT PRIMARY KEY, value TEXT)"_s));

    EXPECT_EQ(SQLITE_DONE, database->statement("INSERT INTO Items VALUES (?, ?)"_s, "k1"_s, "v1"_s).execute());
    EXPECT_EQ(SQLITE_DONE, database->execute("INSERT INTO Items VALUES (?, ?)"_s, "k2"_s, "v2"_s));

    // Stop after the first SQLITE_ROW without stepping to SQLITE_DONE.
    auto firstKey = database->statement("SELECT key FROM Items ORDER BY key"_s).with([](WebCore::SQLiteStatement& statement) {
        EXPECT_EQ(SQLITE_ROW, statement.step());
        return statement.columnText(0);
    });
    ASSERT_TRUE(firstKey.has_value());
    EXPECT_EQ("k1"_s, *firstKey);

    auto uncachedFirstKey = database->statement(WebCore::CacheStatement::No, "SELECT key FROM Items ORDER BY key"_s).with([](WebCore::SQLiteStatement& statement) {
        EXPECT_EQ(SQLITE_ROW, statement.step());
        return statement.columnText(0);
    });
    ASSERT_TRUE(uncachedFirstKey.has_value());
    EXPECT_EQ("k1"_s, *uncachedFirstKey);

    // If either statement stayed at SQLITE_ROW, the WAL checkpoint would report busy == 1.
    auto checkpointResult = database->statement(WebCore::CacheStatement::No, "PRAGMA wal_checkpoint(TRUNCATE)"_s).with([](WebCore::SQLiteStatement& statement) {
        EXPECT_EQ(SQLITE_ROW, statement.step());
        EXPECT_EQ(0, statement.columnInt(0));
        EXPECT_EQ(0, statement.columnInt(1));
    });
    EXPECT_TRUE(checkpointResult.has_value());

    database->close();
}

} // namespace TestWebKitAPI
