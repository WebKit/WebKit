/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "PrivateClickMeasurementDatabase.h"

#include "Logging.h"
#include "PrivateClickMeasurementDebugInfo.h"
#include "PrivateClickMeasurementManager.h"
#include "PrivateClickMeasurementPersistentStore.h"
#include <WebCore/RegistrableDomain.h>
#include <WebCore/SQLiteStatement.h>
#include <WebCore/SQLiteTransaction.h>
#include <wtf/SuspendableWorkQueue.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebKit::PCM {

constexpr auto setUnattributedPrivateClickMeasurementAsExpiredQuery = "UPDATE UnattributedPrivateClickMeasurement SET timeOfAdClick = -1.0"_s;
constexpr auto insertUnattributedPrivateClickMeasurementQuery = "INSERT OR REPLACE INTO UnattributedPrivateClickMeasurement (sourceSiteDomainID, destinationSiteDomainID, "
    "sourceID, timeOfAdClick, token, signature, keyID, sourceApplicationBundleID) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"_s;
constexpr auto insertAttributedPrivateClickMeasurementQuery = "INSERT OR REPLACE INTO AttributedPrivateClickMeasurement (sourceSiteDomainID, destinationSiteDomainID, "
    "sourceID, attributionTriggerData, priority, timeOfAdClick, earliestTimeToSendToSource, token, signature, keyID, earliestTimeToSendToDestination, sourceApplicationBundleID, destinationToken, destinationSignature, destinationKeyID) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"_s;
constexpr auto findUnattributedQuery = "SELECT * FROM UnattributedPrivateClickMeasurement WHERE sourceSiteDomainID = ? AND destinationSiteDomainID = ? AND sourceApplicationBundleID = ?"_s;
constexpr auto findAttributedQuery = "SELECT * FROM AttributedPrivateClickMeasurement WHERE sourceSiteDomainID = ? AND destinationSiteDomainID = ? AND sourceApplicationBundleID = ?"_s;
constexpr auto removeUnattributedQuery = "DELETE FROM UnattributedPrivateClickMeasurement WHERE sourceSiteDomainID = ? AND destinationSiteDomainID = ? AND sourceApplicationBundleID = ?"_s;
constexpr auto allAttributedPrivateClickMeasurementQuery = "SELECT *, MIN(earliestTimeToSendToSource, earliestTimeToSendToDestination) as minVal "
    "FROM AttributedPrivateClickMeasurement WHERE earliestTimeToSendToSource IS NOT NULL AND earliestTimeToSendToDestination IS NOT NULL "
    "UNION ALL SELECT *, earliestTimeToSendToSource as minVal FROM AttributedPrivateClickMeasurement WHERE earliestTimeToSendToDestination IS NULL "
    "UNION ALL SELECT *, earliestTimeToSendToDestination as minVal FROM AttributedPrivateClickMeasurement WHERE earliestTimeToSendToSource IS NULL ORDER BY minVal"_s;
constexpr auto allUnattributedPrivateClickMeasurementAttributionsQuery = "SELECT * FROM UnattributedPrivateClickMeasurement"_s;
constexpr auto clearExpiredPrivateClickMeasurementQuery = "DELETE FROM UnattributedPrivateClickMeasurement WHERE ? > timeOfAdClick"_s;
constexpr auto markReportAsSentToSourceQuery = "UPDATE AttributedPrivateClickMeasurement SET earliestTimeToSendToSource = null WHERE sourceSiteDomainID = ? AND destinationSiteDomainID = ? AND sourceApplicationBundleID = ?"_s;
constexpr auto markReportAsSentToDestinationQuery = "UPDATE AttributedPrivateClickMeasurement SET earliestTimeToSendToDestination = null WHERE sourceSiteDomainID = ? AND destinationSiteDomainID = ? AND sourceApplicationBundleID = ?"_s;
constexpr auto earliestTimesToSendQuery = "SELECT earliestTimeToSendToSource, earliestTimeToSendToDestination FROM AttributedPrivateClickMeasurement WHERE sourceSiteDomainID = ? AND destinationSiteDomainID = ? AND sourceApplicationBundleID = ?"_s;
constexpr auto domainIDFromStringQuery = "SELECT domainID FROM PCMObservedDomains WHERE registrableDomain = ?"_s;
constexpr auto domainStringFromDomainIDQuery = "SELECT registrableDomain FROM PCMObservedDomains WHERE domainID = ?"_s;
constexpr auto createUnattributedPrivateClickMeasurement = "CREATE TABLE UnattributedPrivateClickMeasurement ("
    "sourceSiteDomainID INTEGER NOT NULL, destinationSiteDomainID INTEGER NOT NULL, sourceID INTEGER NOT NULL, "
    "timeOfAdClick REAL NOT NULL, token TEXT, signature TEXT, keyID TEXT, sourceApplicationBundleID TEXT, FOREIGN KEY(sourceSiteDomainID) "
    "REFERENCES PCMObservedDomains(domainID) ON DELETE CASCADE, FOREIGN KEY(destinationSiteDomainID) REFERENCES "
    "PCMObservedDomains(domainID) ON DELETE CASCADE)"_s;
constexpr auto createAttributedPrivateClickMeasurement = "CREATE TABLE AttributedPrivateClickMeasurement ("
    "sourceSiteDomainID INTEGER NOT NULL, destinationSiteDomainID INTEGER NOT NULL, sourceID INTEGER NOT NULL, "
    "attributionTriggerData INTEGER NOT NULL, priority INTEGER NOT NULL, timeOfAdClick REAL NOT NULL, "
    "earliestTimeToSendToSource REAL, token TEXT, signature TEXT, keyID TEXT, earliestTimeToSendToDestination REAL, sourceApplicationBundleID TEXT, "
    "destinationToken TEXT, destinationSignature TEXT, destinationKeyID TEXT, "
    "FOREIGN KEY(sourceSiteDomainID) REFERENCES PCMObservedDomains(domainID) ON DELETE CASCADE, FOREIGN KEY(destinationSiteDomainID) REFERENCES "
    "PCMObservedDomains(domainID) ON DELETE CASCADE)"_s;
constexpr auto createUniqueIndexUnattributedPrivateClickMeasurement = "CREATE UNIQUE INDEX IF NOT EXISTS UnattributedPrivateClickMeasurement_sourceSiteDomainID_destinationSiteDomainID_sourceApplicationBundleID on UnattributedPrivateClickMeasurement ( sourceSiteDomainID, destinationSiteDomainID, sourceApplicationBundleID )"_s;
constexpr auto createUniqueIndexAttributedPrivateClickMeasurement = "CREATE UNIQUE INDEX IF NOT EXISTS AttributedPrivateClickMeasurement_sourceSiteDomainID_destinationSiteDomainID_sourceApplicationBundleID on AttributedPrivateClickMeasurement ( sourceSiteDomainID, destinationSiteDomainID, sourceApplicationBundleID )"_s;
constexpr auto createPCMObservedDomain = "CREATE TABLE PCMObservedDomains ("
    "domainID INTEGER PRIMARY KEY, registrableDomain TEXT NOT NULL UNIQUE ON CONFLICT FAIL)"_s;
constexpr auto insertObservedDomainQuery = "INSERT INTO PCMObservedDomains (registrableDomain) VALUES (?)"_s;
constexpr auto clearAllPrivateClickMeasurementQuery = "DELETE FROM PCMObservedDomains WHERE domainID LIKE ?"_s;

NODELETE static WeakHashSet<Database>& allDatabases()
{
    RELEASE_ASSERT(!RunLoop::isMain());
    static NeverDestroyed<WeakHashSet<Database>> set;
    return set;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(Database);

Ref<Database> Database::create(WorkQueue& queue, const String& storageDirectory)
{
    return adoptRef(*new Database(queue, storageDirectory));
}

Database::Database(WorkQueue& queue, const String& storageDirectory)
    : DatabaseUtilities(queue, FileSystem::pathByAppendingComponent(storageDirectory, "pcm.db"_s))
{
    ASSERT(!RunLoop::isMain());
    openDatabaseAndCreateSchemaIfNecessary();
    enableForeignKeys();
    addDestinationTokenColumnsIfNecessary();
    allDatabases().add(*this);
}

Database::~Database()
{
    assertIsCurrent(m_queue);
    close();
    allDatabases().remove(*this);
}

const MemoryCompactLookupOnlyRobinHoodHashMap<String, TableAndIndexPair>& Database::expectedTableAndIndexQueries()
{
    static NeverDestroyed expectedTableAndIndexQueries = MemoryCompactLookupOnlyRobinHoodHashMap<String, TableAndIndexPair> {
        { "PCMObservedDomains"_s, std::make_pair<String, std::optional<String>>(createPCMObservedDomain, std::nullopt) },
        { "UnattributedPrivateClickMeasurement"_s, std::make_pair<String, std::optional<String>>(createUnattributedPrivateClickMeasurement, stripIndexQueryToMatchStoredValue(createUniqueIndexUnattributedPrivateClickMeasurement)) },
        { "AttributedPrivateClickMeasurement"_s, std::make_pair<String, std::optional<String>>(createAttributedPrivateClickMeasurement, stripIndexQueryToMatchStoredValue(createUniqueIndexAttributedPrivateClickMeasurement)) },
    };

    return expectedTableAndIndexQueries;
}

std::span<const ASCIILiteral> Database::sortedTables()
{
    static std::array sortedTables {
        "PCMObservedDomains"_s,
        "UnattributedPrivateClickMeasurement"_s,
        "AttributedPrivateClickMeasurement"_s
    };

    return sortedTables;
}

void Database::interruptAllDatabases()
{
    assertIsCurrent(PersistentStore::sharedWorkQueueSingleton());
    for (Ref database : allDatabases())
        database->interrupt();
}

bool Database::createUniqueIndices()
{
    if (m_database->execute(WebCore::CacheStatement::No, createUniqueIndexUnattributedPrivateClickMeasurement) != SQLITE_DONE
        || m_database->execute(WebCore::CacheStatement::No, createUniqueIndexAttributedPrivateClickMeasurement) != SQLITE_DONE) {
        LOG_ERROR("Error creating indexes");
        return false;
    }
    return true;
}

bool Database::createSchema()
{
    assertIsCurrent(m_queue);

    if (m_database->execute(WebCore::CacheStatement::No, createPCMObservedDomain) != SQLITE_DONE) {
        LOG_ERROR("Could not create PCMObservedDomains table in database (%i) - %s", m_database->lastError(), m_database->lastErrorMsg());
        return false;
    }

    if (m_database->execute(WebCore::CacheStatement::No, createUnattributedPrivateClickMeasurement) != SQLITE_DONE) {
        LOG_ERROR("Could not create UnattributedPrivateClickMeasurement table in database (%i) - %s", m_database->lastError(), m_database->lastErrorMsg());
        return false;
    }

    if (m_database->execute(WebCore::CacheStatement::No, createAttributedPrivateClickMeasurement) != SQLITE_DONE) {
        LOG_ERROR("Could not create AttributedPrivateClickMeasurement table in database (%i) - %s", m_database->lastError(), m_database->lastErrorMsg());
        return false;
    }

    if (m_database->execute(WebCore::CacheStatement::No, createUniqueIndexUnattributedPrivateClickMeasurement) != SQLITE_DONE
        || m_database->execute(WebCore::CacheStatement::No, createUniqueIndexAttributedPrivateClickMeasurement) != SQLITE_DONE) {
        LOG_ERROR("Error creating indexes");
        return false;
    }
    return true;
}

void Database::insertPrivateClickMeasurement(WebCore::PrivateClickMeasurement&& attribution, PrivateClickMeasurementAttributionType attributionType)
{
    assertIsCurrent(m_queue);

    auto transactionScope = beginTransactionIfNecessary();

    auto sourceID = ensureDomainID(attribution.sourceSite().registrableDomain);
    auto attributionDestinationID = ensureDomainID(attribution.destinationSite().registrableDomain);
    if (!sourceID || !attributionDestinationID)
        return;

    auto& sourceSecretToken = attribution.sourceSecretToken();
    if (attributionType == PrivateClickMeasurementAttributionType::Attributed) {
        auto attributionTriggerData = attribution.attributionTriggerData() ? attribution.attributionTriggerData().value().data : -1;
        auto priority = attribution.attributionTriggerData() ? attribution.attributionTriggerData().value().priority : -1;
        auto sourceEarliestTimeToSend = attribution.timesToSend().sourceEarliestTimeToSend ? attribution.timesToSend().sourceEarliestTimeToSend.value().secondsSinceEpoch().value() : -1;
        auto destinationSecretToken = attribution.attributionTriggerData() ? attribution.attributionTriggerData().value().destinationSecretToken : std::nullopt;
        auto destinationEarliestTimeToSend = attribution.timesToSend().destinationEarliestTimeToSend ? attribution.timesToSend().destinationEarliestTimeToSend.value().secondsSinceEpoch().value() : -1;

        // We should never be inserting an attributed private click measurement value into the database without valid report times.
        ASSERT(sourceEarliestTimeToSend != -1 || destinationEarliestTimeToSend != -1);

        int insertResult = m_database->execute(
            insertAttributedPrivateClickMeasurementQuery,
            *sourceID,
            *attributionDestinationID,
            attribution.sourceID(),
            attributionTriggerData,
            priority,
            attribution.timeOfAdClick().secondsSinceEpoch().value(),
            sourceEarliestTimeToSend,
            sourceSecretToken ? sourceSecretToken->tokenBase64URL : emptyString(),
            sourceSecretToken ? sourceSecretToken->signatureBase64URL : emptyString(),
            sourceSecretToken ? sourceSecretToken->keyIDBase64URL : emptyString(),
            destinationEarliestTimeToSend,
            attribution.sourceApplicationBundleID(),
            destinationSecretToken ? destinationSecretToken->tokenBase64URL : emptyString(),
            destinationSecretToken ? destinationSecretToken->signatureBase64URL : emptyString(),
            destinationSecretToken ? destinationSecretToken->keyIDBase64URL : emptyString());
        if (insertResult != SQLITE_DONE) {
            RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::insertPrivateClickMeasurement insertAttributedPrivateClickMeasurementQuery, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
            ASSERT_NOT_REACHED();
        }
        return;
    }

    ASSERT(attributionType == PrivateClickMeasurementAttributionType::Unattributed);

    int insertResult = m_database->execute(
        insertUnattributedPrivateClickMeasurementQuery,
        *sourceID,
        *attributionDestinationID,
        attribution.sourceID(),
        attribution.timeOfAdClick().secondsSinceEpoch().value(),
        sourceSecretToken ? sourceSecretToken->tokenBase64URL : emptyString(),
        sourceSecretToken ? sourceSecretToken->signatureBase64URL : emptyString(),
        sourceSecretToken ? sourceSecretToken->keyIDBase64URL : emptyString(),
        attribution.sourceApplicationBundleID());
    if (insertResult != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::insertPrivateClickMeasurement insertUnattributedPrivateClickMeasurementQuery, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

void Database::markAllUnattributedPrivateClickMeasurementAsExpiredForTesting()
{
    assertIsCurrent(m_queue);
    if (m_database->execute(WebCore::CacheStatement::No, setUnattributedPrivateClickMeasurementAsExpiredQuery) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::markAllUnattributedPrivateClickMeasurementAsExpiredForTesting, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

std::pair<std::optional<Database::UnattributedPrivateClickMeasurement>, std::optional<Database::AttributedPrivateClickMeasurement>> Database::findPrivateClickMeasurement(const WebCore::PCM::SourceSite& sourceSite, const WebCore::PCM::AttributionDestinationSite& destinationSite, const ApplicationBundleIdentifier& applicationBundleIdentifier)
{
    assertIsCurrent(m_queue);
    auto sourceSiteDomainID = domainID(sourceSite.registrableDomain);
    auto destinationSiteDomainID = domainID(destinationSite.registrableDomain);
    if (!sourceSiteDomainID || !destinationSiteDomainID)
        return std::make_pair(std::nullopt, std::nullopt);

    auto unattributedResult = m_database->statement(findUnattributedQuery, *sourceSiteDomainID, *destinationSiteDomainID, applicationBundleIdentifier).with([&](WebCore::SQLiteStatement& statement) -> std::optional<UnattributedPrivateClickMeasurement> {
        if (statement.step() == SQLITE_ROW)
            return buildPrivateClickMeasurementFromDatabase(statement, PrivateClickMeasurementAttributionType::Unattributed);
        return std::nullopt;
    });
    if (!unattributedResult) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::findPrivateClickMeasurement findUnattributedQuery, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return std::make_pair(std::nullopt, std::nullopt);
    }

    auto attributedResult = m_database->statement(findAttributedQuery, *sourceSiteDomainID, *destinationSiteDomainID, applicationBundleIdentifier).with([&](WebCore::SQLiteStatement& statement) -> std::optional<AttributedPrivateClickMeasurement> {
        if (statement.step() == SQLITE_ROW)
            return buildPrivateClickMeasurementFromDatabase(statement, PrivateClickMeasurementAttributionType::Attributed);
        return std::nullopt;
    });
    if (!attributedResult) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::findPrivateClickMeasurement findAttributedQuery, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return std::make_pair(WTF::move(*unattributedResult), std::nullopt);
    }

    return std::make_pair(WTF::move(*unattributedResult), WTF::move(*attributedResult));
}

std::pair<std::optional<WebCore::PCM::AttributionSecondsUntilSendData>, DebugInfo> Database::attributePrivateClickMeasurement(const WebCore::PCM::SourceSite& sourceSite, const WebCore::PCM::AttributionDestinationSite& destinationSite, const ApplicationBundleIdentifier& applicationBundleIdentifier, WebCore::PCM::AttributionTriggerData&& attributionTriggerData, WebCore::PrivateClickMeasurement::IsRunningLayoutTest isRunningTest)
{
    assertIsCurrent(m_queue);

    // We should always clear expired clicks from the database before scheduling an attribution.
    clearExpiredPrivateClickMeasurement();
    if (!attributionTriggerData.isValid()) {
        RELEASE_LOG_INFO(PrivateClickMeasurement, "Got an invalid attribution.");
        return { std::nullopt, {{{ MessageLevel::Error, "[Private Click Measurement] Got an invalid attribution."_s }}} };
    }

    DebugInfo debugInfo;
    auto data = attributionTriggerData.data;
    auto priority = attributionTriggerData.priority;
    RELEASE_LOG_INFO(PrivateClickMeasurement, "Got an attribution with attribution trigger data: %u and priority: %u.", data, priority);
    debugInfo.messages.append({ MessageLevel::Info, makeString("[Private Click Measurement] Got an attribution with attribution trigger data: '"_s, data, "' and priority: '"_s, priority, "'."_s) });

    WebCore::PCM::AttributionSecondsUntilSendData secondsUntilSend { std::nullopt, std::nullopt };

    auto attribution = findPrivateClickMeasurement(sourceSite, destinationSite, applicationBundleIdentifier);
    auto& previouslyUnattributed = attribution.first;
    auto& previouslyAttributed = attribution.second;

    if (previouslyUnattributed) {
        // Always convert the pending attribution and remove it from the unattributed map.
        removeUnattributed(*previouslyUnattributed);
        secondsUntilSend = previouslyUnattributed.value().attributeAndGetEarliestTimeToSend(WTF::move(attributionTriggerData), isRunningTest);

        // We should always have a valid secondsUntilSend value for a previouslyUnattributed value because there can be no previous attribution with a higher priority.
        if (!secondsUntilSend.hasValidSecondsUntilSendValues()) {
            ASSERT_NOT_REACHED();
            return { std::nullopt, WTF::move(debugInfo) };
        }

        RELEASE_LOG_INFO(PrivateClickMeasurement, "Converted a stored ad click with attribution trigger data: %u and priority: %u.", data, priority);
        debugInfo.messages.append({ MessageLevel::Info, makeString("[Private Click Measurement] Converted a stored ad click with attribution trigger data: '"_s, data, "' and priority: '"_s, priority, "'."_s) });

        // If there is no previous attribution, or the new attribution has higher priority, insert/update the database.
        if (!previouslyAttributed || previouslyUnattributed.value().hasHigherPriorityThan(*previouslyAttributed)) {
            insertPrivateClickMeasurement(WTF::move(*previouslyUnattributed), PrivateClickMeasurementAttributionType::Attributed);

            RELEASE_LOG_INFO(PrivateClickMeasurement, "Replaced a previously converted ad click with a new one with attribution data: %u and priority: %u because it had higher priority.", data, priority);
            debugInfo.messages.append({ MessageLevel::Info, makeString("[Private Click Measurement] Replaced a previously converted ad click with a new one with attribution trigger data: '"_s, data, "' and priority: '"_s, priority, "' because it had higher priority."_s) });
        }
    } else if (previouslyAttributed) {
        // If we have no new attribution, re-attribute the old one to respect the new priority, but only if this report has
        // not been sent to the source or destination site yet.
        if (!previouslyAttributed.value().hasPreviouslyBeenReported()) {
            auto secondsUntilSend = previouslyAttributed.value().attributeAndGetEarliestTimeToSend(WTF::move(attributionTriggerData), isRunningTest);
            if (!secondsUntilSend.hasValidSecondsUntilSendValues())
                return { std::nullopt, WTF::move(debugInfo) };

            insertPrivateClickMeasurement(WTF::move(*previouslyAttributed), PrivateClickMeasurementAttributionType::Attributed);

            RELEASE_LOG_INFO(PrivateClickMeasurement, "Re-converted an ad click with a new one with attribution trigger data: %u and priority: %u because it had higher priority.", data, priority);
            debugInfo.messages.append({ MessageLevel::Info, makeString("[Private Click Measurement] Re-converted an ad click with a new one with attribution trigger data: '"_s, data, "' and priority: '"_s, priority, "'' because it had higher priority."_s) });
        }
    }

    if (!secondsUntilSend.hasValidSecondsUntilSendValues())
        return { std::nullopt, WTF::move(debugInfo) };

    return { secondsUntilSend, WTF::move(debugInfo) };
}

void Database::removeUnattributed(WebCore::PrivateClickMeasurement& attribution)
{
    assertIsCurrent(m_queue);
    auto sourceSiteDomainID = domainID(attribution.sourceSite().registrableDomain);
    auto destinationSiteDomainID = domainID(attribution.destinationSite().registrableDomain);
    if (!sourceSiteDomainID || !destinationSiteDomainID)
        return;

    if (m_database->execute(removeUnattributedQuery, *sourceSiteDomainID, *destinationSiteDomainID, attribution.sourceApplicationBundleID()) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::removeUnattributed, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

Vector<WebCore::PrivateClickMeasurement> Database::allAttributedPrivateClickMeasurement()
{
    assertIsCurrent(m_queue);
    auto result = m_database->statement(WebCore::CacheStatement::No, allAttributedPrivateClickMeasurementQuery).with([&](WebCore::SQLiteStatement& statement) {
        Vector<WebCore::PrivateClickMeasurement> attributions;
        while (statement.step() == SQLITE_ROW)
            attributions.append(buildPrivateClickMeasurementFromDatabase(statement, PrivateClickMeasurementAttributionType::Attributed));
        return attributions;
    });
    if (!result) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::allAttributedPrivateClickMeasurement, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return { };
    }

    return WTF::move(*result);
}

String Database::privateClickMeasurementToStringForTesting() const
{
    assertIsCurrent(m_queue);
    auto hasData = m_database->statement(WebCore::CacheStatement::No, "SELECT (SELECT COUNT(*) FROM UnattributedPrivateClickMeasurement) as cnt1, (SELECT COUNT(*) FROM AttributedPrivateClickMeasurement) as cnt2"_s).with([](WebCore::SQLiteStatement& statement) -> std::expected<bool, int> {
        int stepResult = statement.step();
        if (stepResult != SQLITE_ROW)
            return makeUnexpected(stepResult);
        return statement.columnInt(0) || statement.columnInt(1);
    });
    if (!hasData) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::privateClickMeasurementToStringForTesting failed, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return { };
    }

    if (!*hasData)
        return "\nNo stored Private Click Measurement data.\n"_s;

    unsigned unattributedNumber = 0;
    StringBuilder builder;
    auto unattributedResult = m_database->statement(WebCore::CacheStatement::No, allUnattributedPrivateClickMeasurementAttributionsQuery).with([&](WebCore::SQLiteStatement& statement) {
        while (statement.step() == SQLITE_ROW) {
            auto prefix = unattributedNumber ? ""_s : "Unattributed Private Click Measurements:"_s;
            builder.append(prefix, "\nWebCore::PrivateClickMeasurement "_s, ++unattributedNumber, '\n',
                attributionToStringForTesting(buildPrivateClickMeasurementFromDatabase(statement, PrivateClickMeasurementAttributionType::Unattributed)));
        }
    });
    if (!unattributedResult) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::privateClickMeasurementToStringForTesting, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return { };
    }

    auto attributedResult = m_database->statement(WebCore::CacheStatement::No, allAttributedPrivateClickMeasurementQuery).with([&](WebCore::SQLiteStatement& statement) {
        unsigned attributedNumber = 0;
        while (statement.step() == SQLITE_ROW) {
            if (!attributedNumber)
                builder.append(unattributedNumber ? "\n"_s : ""_s, "Attributed Private Click Measurements:"_s);
            builder.append("\nWebCore::PrivateClickMeasurement "_s, ++attributedNumber + unattributedNumber, '\n',
                attributionToStringForTesting(buildPrivateClickMeasurementFromDatabase(statement, PrivateClickMeasurementAttributionType::Attributed)));
        }
    });
    if (!attributedResult) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::privateClickMeasurementToStringForTesting, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return { };
    }

    return builder.toString();
}

String Database::attributionToStringForTesting(const WebCore::PrivateClickMeasurement& pcm) const
{
    assertIsCurrent(m_queue);
    auto sourceSiteDomain = pcm.sourceSite().registrableDomain;
    auto destinationSiteDomain = pcm.destinationSite().registrableDomain;
    auto sourceID = pcm.sourceID();

    StringBuilder builder;
    builder.append("Source site: "_s, sourceSiteDomain, "\nAttribute on site: "_s, destinationSiteDomain, "\nSource ID: "_s, sourceID);

    if (auto& triggerData = pcm.attributionTriggerData()) {
        auto attributionTriggerData = triggerData->data;
        auto priority = triggerData->priority;
        auto earliestTimeToSend = pcm.timesToSend().sourceEarliestTimeToSend;

        builder.append("\nAttribution trigger data: "_s, attributionTriggerData, "\nAttribution priority: "_s, priority, "\nAttribution earliest time to send: "_s);
        if (!earliestTimeToSend)
            builder.append("Not set"_s);
        else {
            auto secondsUntilSend = *earliestTimeToSend - WallTime::now();
            builder.append((secondsUntilSend >= 24_h && secondsUntilSend <= 48_h) ? "Within 24-48 hours"_s : "Outside 24-48 hours"_s);
        }

        builder.append("\nDestination token: "_s);
        if (!triggerData->destinationSecretToken)
            builder.append("Not set"_s);
        else
            builder.append("\ntoken: "_s, triggerData->destinationSecretToken->tokenBase64URL, "\nsignature: "_s, triggerData->destinationSecretToken->signatureBase64URL, "\nkey: "_s, triggerData->destinationSecretToken->keyIDBase64URL);
    } else
        builder.append("\nNo attribution trigger data."_s);
    builder.append("\nApplication bundle identifier: "_s, pcm.sourceApplicationBundleID(), '\n');

    return builder.toString();
}

void Database::markAttributedPrivateClickMeasurementsAsExpiredForTesting()
{
    assertIsCurrent(m_queue);
    auto expiredTimeToSend = WallTime::now() - 1_h;

    auto transactionScope = beginTransactionIfNecessary();

    if (m_database->execute(WebCore::CacheStatement::No, "UPDATE AttributedPrivateClickMeasurement SET earliestTimeToSendToSource = ?"_s, static_cast<int>(expiredTimeToSend.secondsSinceEpoch().value())) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::markAttributedPrivateClickMeasurementsAsExpiredForTesting, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }

    if (m_database->execute(WebCore::CacheStatement::No, "UPDATE AttributedPrivateClickMeasurement SET earliestTimeToSendToDestination = null"_s) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::markAttributedPrivateClickMeasurementsAsExpiredForTesting, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

Vector<WebCore::RegistrableDomain> Database::fetchRegistrableDomains() const
{
    assertIsCurrent(m_queue);

    return m_database->statement(WebCore::CacheStatement::No, "SELECT registrableDomain FROM PCMObservedDomains;"_s).with([](WebCore::SQLiteStatement& statement) {
        Vector<WebCore::RegistrableDomain> domains;
        while (statement.step() == SQLITE_ROW) {
            String domainString = statement.columnText(0);
            if (!domainString.isEmpty())
                domains.append(WebCore::RegistrableDomain::uncheckedCreateFromHost(domainString));
        }
        return domains;
    }).value_or(Vector<WebCore::RegistrableDomain> { });
}

void Database::clearPrivateClickMeasurement(std::optional<WebCore::RegistrableDomain> domain)
{
    assertIsCurrent(m_queue);

    // Default to clear all entries if no domain is specified.
    String bindParameter;
    if (domain) {
        auto domainIDToMatch = domainID(*domain);
        if (!domainIDToMatch)
            return;

        bindParameter = String::number(*domainIDToMatch);
    } else
        bindParameter = "%"_s;

    auto transactionScope = beginTransactionIfNecessary();

    if (m_database->execute(WebCore::CacheStatement::No, clearAllPrivateClickMeasurementQuery, bindParameter) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - ResourceLoadStatisticsStore::clearPrivateClickMeasurement clearAllPrivateClickMeasurementScopedStatement, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

void Database::clearExpiredPrivateClickMeasurement()
{
    assertIsCurrent(m_queue);
    auto expirationTimeFrame = WallTime::now() - WebCore::PrivateClickMeasurement::maxAge();
    if (m_database->execute(WebCore::CacheStatement::No, clearExpiredPrivateClickMeasurementQuery, expirationTimeFrame.secondsSinceEpoch().value()) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::clearExpiredPrivateClickMeasurement, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

void Database::clearSentAttribution(WebCore::PrivateClickMeasurement&& attribution, WebCore::PCM::AttributionReportEndpoint attributionReportEndpoint)
{
    assertIsCurrent(m_queue);
    auto timesToSend = earliestTimesToSend(attribution);
    auto sourceEarliestTimeToSend = timesToSend.first;
    auto destinationEarliestTimeToSend = timesToSend.second;

    auto sourceSiteDomainID = domainID(attribution.sourceSite().registrableDomain);
    auto destinationSiteDomainID = domainID(attribution.destinationSite().registrableDomain);
    auto sourceApplicationBundleID = attribution.sourceApplicationBundleID();

    if (!sourceSiteDomainID || !destinationSiteDomainID)
        return;

    switch (attributionReportEndpoint) {
    case WebCore::PCM::AttributionReportEndpoint::Source:
        if (!sourceEarliestTimeToSend) {
            ASSERT_NOT_REACHED();
            return;
        }
        markReportAsSentToSource(*sourceSiteDomainID, *destinationSiteDomainID, sourceApplicationBundleID);
        sourceEarliestTimeToSend = std::nullopt;
        break;
    case WebCore::PCM::AttributionReportEndpoint::Destination:
        if (!destinationEarliestTimeToSend) {
            ASSERT_NOT_REACHED();
            return;
        }
        markReportAsSentToDestination(*sourceSiteDomainID, *destinationSiteDomainID, sourceApplicationBundleID);
        destinationEarliestTimeToSend = std::nullopt;
    }

    // Don't clear the attribute from the database unless it has been reported both to the source and destination site.
    if (destinationEarliestTimeToSend || sourceEarliestTimeToSend)
        return;

    if (m_database->execute(WebCore::CacheStatement::No, "DELETE FROM AttributedPrivateClickMeasurement WHERE sourceSiteDomainID = ? AND destinationSiteDomainID = ? AND sourceApplicationBundleID = ?"_s, *sourceSiteDomainID, *destinationSiteDomainID, sourceApplicationBundleID) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::clearSentAttribution failed to step, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

void Database::markReportAsSentToDestination(SourceDomainID sourceSiteDomainID, DestinationDomainID destinationSiteDomainID, const ApplicationBundleIdentifier& sourceApplicationBundleID)
{
    assertIsCurrent(m_queue);
    if (m_database->execute(markReportAsSentToDestinationQuery, sourceSiteDomainID, destinationSiteDomainID, sourceApplicationBundleID) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "Database::markReportAsSentToDestination, error message: %" PUBLIC_LOG_STRING, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

void Database::markReportAsSentToSource(SourceDomainID sourceSiteDomainID, DestinationDomainID destinationSiteDomainID, const ApplicationBundleIdentifier& sourceApplicationBundleID)
{
    assertIsCurrent(m_queue);
    if (m_database->execute(markReportAsSentToSourceQuery, sourceSiteDomainID, destinationSiteDomainID, sourceApplicationBundleID) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "Database::markReportAsSentToSource, error message: %" PUBLIC_LOG_STRING, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
    }
}

std::pair<std::optional<Database::SourceEarliestTimeToSend>, std::optional<Database::DestinationEarliestTimeToSend>> Database::earliestTimesToSend(const WebCore::PrivateClickMeasurement& attribution)
{
    assertIsCurrent(m_queue);
    auto sourceSiteDomainID = domainID(attribution.sourceSite().registrableDomain);
    auto destinationSiteDomainID = domainID(attribution.destinationSite().registrableDomain);

    if (!sourceSiteDomainID || !destinationSiteDomainID)
        return std::make_pair(std::nullopt, std::nullopt);

    auto times = m_database->statement(earliestTimesToSendQuery, *sourceSiteDomainID, *destinationSiteDomainID, attribution.sourceApplicationBundleID()).with([](WebCore::SQLiteStatement& statement) -> std::expected<std::pair<std::optional<SourceEarliestTimeToSend>, std::optional<DestinationEarliestTimeToSend>>, int> {
        int stepResult = statement.step();
        if (stepResult != SQLITE_ROW)
            return makeUnexpected(stepResult);

        std::optional<SourceEarliestTimeToSend> earliestTimeToSendToSource;
        std::optional<DestinationEarliestTimeToSend> earliestTimeToSendToDestination;

        // A value of 0.0 indicates that the report has been sent to the respective site.
        if (statement.columnDouble(0) > 0.0)
            earliestTimeToSendToSource = statement.columnDouble(0);

        if (statement.columnDouble(1) > 0.0)
            earliestTimeToSendToDestination = statement.columnDouble(1);

        return std::make_pair(earliestTimeToSendToSource, earliestTimeToSendToDestination);
    });
    if (!times) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "Database::earliestTimesToSend, error message: %" PUBLIC_LOG_STRING, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return { };
    }

    return *times;
}

std::optional<Database::DomainID> Database::domainID(const WebCore::RegistrableDomain& domain)
{
    assertIsCurrent(m_queue);

    auto result = m_database->statement(domainIDFromStringQuery, domain.string()).with([](WebCore::SQLiteStatement& statement) -> std::optional<DomainID> {
        if (statement.step() != SQLITE_ROW)
            return std::nullopt;
        return statement.columnInt(0);
    });
    if (!result) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::domainIDFromString failed. Error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }

    return *result;
}

String Database::getDomainStringFromDomainID(DomainID domainID) const
{
    assertIsCurrent(m_queue);
    auto result = m_database->statement(domainStringFromDomainIDQuery, domainID).with([](WebCore::SQLiteStatement& statement) {
        return statement.step() == SQLITE_ROW ? statement.columnText(0) : emptyString();
    });
    if (!result) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::getDomainStringFromDomainID. Statement failed to prepare or bind, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return emptyString();
    }

    return *result;
}

std::optional<Database::DomainID> Database::ensureDomainID(const WebCore::RegistrableDomain& domain)
{
    if (auto existingID = domainID(domain))
        return existingID;

    if (m_database->execute(insertObservedDomainQuery, domain.string()) != SQLITE_DONE) {
        RELEASE_LOG_ERROR(PrivateClickMeasurement, "%p - Database::ensureDomainID failed to commit, error message: %" PRIVATE_LOG_STRING, this, m_database->lastErrorMsg());
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }
    return domainID(domain);
}

void Database::addDestinationTokenColumnsIfNecessary()
{
    constexpr auto attributedTableName = "AttributedPrivateClickMeasurement"_s;
    String destinationKeyIDColumnName("destinationKeyID"_s);
    auto columns = columnsForTable(attributedTableName);
    if (!columns.size() || columns.last() != destinationKeyIDColumnName) {
        addMissingColumnToTable(attributedTableName, "destinationToken TEXT"_s);
        addMissingColumnToTable(attributedTableName, "destinationSignature TEXT"_s);
        addMissingColumnToTable(attributedTableName, "destinationKeyID TEXT"_s);
    }
}

} // namespace WebKit::PCM
