/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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
#include "BackgroundFetchEngine.h"

#include "BackgroundFetchInformation.h"
#include "BackgroundFetchRecordInformation.h"
#include "ExceptionData.h"
#include "Logging.h"
#include "RetrieveRecordsOptions.h"
#include "SWServerRegistration.h"
#include "SWServerToContextConnection.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BackgroundFetchEngine);

BackgroundFetchEngine::BackgroundFetchEngine(SWServer& server)
    : m_server(server)
    , m_store(server.createBackgroundFetchStore())
{
}

// https://wicg.github.io/background-fetch/#dom-backgroundfetchmanager-fetch starting from step 8.3
void BackgroundFetchEngine::startBackgroundFetch(SWServerRegistration& registration, const String& backgroundFetchIdentifier, Vector<BackgroundFetchRequest>&& requests, BackgroundFetchOptions&& options, ExceptionOrBackgroundFetchInformationCallback&& callback)
{
    bool hasFetchesForRegistration = false;
    RefPtr<BackgroundFetch> newFetch;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(registration.key());
        if (iterator != fetches->end()) {
            hasFetchesForRegistration = true;
            iterator->value.ensure(backgroundFetchIdentifier, [&] {
                Ref newBackgroundFetch = BackgroundFetch::create(registration, backgroundFetchIdentifier, WTF::move(requests), WTF::move(options), Ref { m_store }, [weakThis = WeakPtr { *this }](auto& fetch) {
                    if (RefPtr protectedThis = weakThis)
                        protectedThis->notifyBackgroundFetchUpdate(fetch);
                });
                newFetch = newBackgroundFetch.ptr();
                return newBackgroundFetch;
            });
        }
    }
    if (!hasFetchesForRegistration) {
        m_store->initializeFetches(registration.key(), [weakThis = WeakPtr { *this }, registration = WeakPtr { registration }, backgroundFetchIdentifier, requests = WTF::move(requests), options = WTF::move(options), callback = WTF::move(callback)]() mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || !registration) {
                callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "BackgroundFetchEngine is gone"_s }));
                return;
            }
            protectedThis->m_fetches.ensure(registration->key(), [] {
                return FetchesMap();
            });
            protectedThis->startBackgroundFetch(*protect(registration), backgroundFetchIdentifier, WTF::move(requests), WTF::move(options), WTF::move(callback));
        });
        return;
    }

    if (!newFetch) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::TypeError, "A background fetch registration already exists"_s }));
        return;
    }

    Ref fetch = newFetch.releaseNonNull();
    fetch->doStore([server = m_server, fetch = WeakPtr { fetch }, callback = WTF::move(callback)](auto result) mutable {
        if (!fetch || !server) {
            callback(makeUnexpected(ExceptionData { ExceptionCode::TypeError, "Background fetch is gone"_s }));
            return;
        }
        switch (result) {
        case BackgroundFetchStore::StoreResult::QuotaError:
            callback(makeUnexpected(ExceptionData { ExceptionCode::QuotaExceededError, "Background fetch requested space is above quota"_s }));
            break;
        case BackgroundFetchStore::StoreResult::InternalError:
            callback(makeUnexpected(ExceptionData { ExceptionCode::TypeError, "Background fetch store operation failed"_s }));
            break;
        case BackgroundFetchStore::StoreResult::OK:
            if (!fetch->pausedFlagIsSet()) {
                protect(fetch)->perform([server = WTF::move(server)](auto& client, auto& request, auto responseDataSize, auto& origin) mutable {
                    return server ? RefPtr { protect(server)->createBackgroundFetchRecordLoader(client, request, responseDataSize, origin) } : nullptr;
                });
            }
            callback(std::optional { fetch->information() });
            break;
        };
    });
}

// https://wicg.github.io/background-fetch/#update-background-fetch-instance-algorithm
void BackgroundFetchEngine::notifyBackgroundFetchUpdate(BackgroundFetch& fetch)
{
    RefPtr server = m_server.get();
    auto information = fetch.information();
    RefPtr registration = server->getRegistration(information.registrationIdentifier);
    if (!registration)
        return;

    // Progress event.
    registration->forEachConnection([&](auto& connection) {
        connection.updateBackgroundFetchRegistration(information);
    });

    if (information.result == BackgroundFetchResult::EmptyString || !information.recordsAvailable)
        return;

    // FIXME: We should delay events if the service worker (or related page) is not running.
    server->fireBackgroundFetchEvent(*registration, WTF::move(information), [weakFetch = WeakPtr { fetch }]() {
        if (RefPtr fetch = weakFetch)
            fetch->unsetRecordsAvailableFlag();
    });
}

void BackgroundFetchEngine::backgroundFetchInformation(SWServerRegistration& registration, const String& backgroundFetchIdentifier, ExceptionOrBackgroundFetchInformationCallback&& callback)
{
    bool hasFetchesForRegistration = false;
    std::optional<Ref<BackgroundFetch>> fetch;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(registration.key());
        if (iterator != fetches->end()) {
            hasFetchesForRegistration = true;
            fetch = iterator->value.getOptional(backgroundFetchIdentifier);
        }
    }
    if (!hasFetchesForRegistration) {
        m_store->initializeFetches(registration.key(), [weakThis = WeakPtr { *this }, registration = WeakPtr { registration }, backgroundFetchIdentifier, callback = WTF::move(callback)]() mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || !registration) {
                callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "BackgroundFetchEngine is gone"_s }));
                return;
            }
            protectedThis->m_fetches.ensure(registration->key(), [] {
                return FetchesMap();
            });
            protectedThis->backgroundFetchInformation(*protect(registration), backgroundFetchIdentifier, WTF::move(callback));
        });
        return;
    }

    if (!fetch) {
        callback(std::optional<BackgroundFetchInformation> { });
        return;
    }
    callback(std::optional { (*fetch)->information() });
}

// https://wicg.github.io/background-fetch/#dom-backgroundfetchmanager-getids
void BackgroundFetchEngine::backgroundFetchIdentifiers(SWServerRegistration& registration, BackgroundFetchIdentifiersCallback&& callback)
{
    std::optional<Vector<String>> identifiers;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(registration.key());
        if (iterator != fetches->end()) {
            identifiers = WTF::compactMap(iterator->value, [](auto& keyValue) -> std::optional<String> {
                if (keyValue.value->isActive())
                    return keyValue.key;
                return std::nullopt;
            });
        }
    }
    if (!identifiers) {
        m_store->initializeFetches(registration.key(), [weakThis = WeakPtr { *this }, registration = WeakPtr { registration }, callback = WTF::move(callback)]() mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || !registration) {
                callback({ });
                return;
            }
            protectedThis->m_fetches.ensure(registration->key(), [] {
                return FetchesMap();
            });
            protectedThis->backgroundFetchIdentifiers(*protect(registration), WTF::move(callback));
        });
        return;
    }

    callback(WTF::move(*identifiers));
}

// https://wicg.github.io/background-fetch/#background-fetch-registration-abort starting from step 3
void BackgroundFetchEngine::abortBackgroundFetch(SWServerRegistration& registration, const String& backgroundFetchIdentifier, AbortBackgroundFetchCallback&& callback)
{
    bool hasFetchesForRegistration = false;
    std::optional<Ref<BackgroundFetch>> fetch;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(registration.key());
        if (iterator != fetches->end()) {
            hasFetchesForRegistration = true;
            fetch = iterator->value.getOptional(backgroundFetchIdentifier);
        }
    }
    if (!hasFetchesForRegistration) {
        m_store->initializeFetches(registration.key(), [weakThis = WeakPtr { *this }, registration = WeakPtr { registration }, backgroundFetchIdentifier, callback = WTF::move(callback)]() mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || !registration) {
                callback(false);
                return;
            }
            protectedThis->m_fetches.ensure(registration->key(), [] {
                return FetchesMap();
            });
            protectedThis->abortBackgroundFetch(*protect(registration), backgroundFetchIdentifier, WTF::move(callback));
        });
        return;
    }

    if (!fetch) {
        callback(false);
        return;
    }
    Ref protectedFetch = WTF::move(*fetch);
    callback(protectedFetch->abort());
}

// https://wicg.github.io/background-fetch/#dom-backgroundfetchregistration-matchall starting from step 3
void BackgroundFetchEngine::matchBackgroundFetch(SWServerRegistration& registration, const String& backgroundFetchIdentifier, RetrieveRecordsOptions&& options, MatchBackgroundFetchCallback&& callback)
{
    bool hasFetchesForRegistration = false;
    std::optional<Ref<BackgroundFetch>> fetch;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(registration.key());
        if (iterator != fetches->end()) {
            hasFetchesForRegistration = true;
            fetch = iterator->value.getOptional(backgroundFetchIdentifier);
        }
    }
    if (!hasFetchesForRegistration) {
        m_store->initializeFetches(registration.key(), [weakThis = WeakPtr { *this }, registration = WeakPtr { registration }, backgroundFetchIdentifier, options = WTF::move(options), callback = WTF::move(callback)]() mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || !registration) {
                callback({ });
                return;
            }
            protectedThis->m_fetches.ensure(registration->key(), [] {
                return FetchesMap();
            });
            protectedThis->matchBackgroundFetch(*protect(registration), backgroundFetchIdentifier, WTF::move(options), WTF::move(callback));
        });
        return;
    }

    if (!fetch) {
        callback({ });
        return;
    }
    Ref protectedFetch = WTF::move(*fetch);
    protectedFetch->match(options, [weakThis = WeakPtr { *this }, callback = WTF::move(callback)](auto&& records) mutable {
        if (!weakThis) {
            callback({ });
            return;
        }
        auto recordsInformation = WTF::map(WTF::move(records), [&](auto&& record) {
            // FIXME: We need a way to remove the record from m_records.
            auto information = record->information();
            weakThis->m_records.add(information.identifier, WTF::move(record));
            return information;
        });
        callback(WTF::move(recordsInformation));
    });
}

void BackgroundFetchEngine::remove(SWServerRegistration& registration)
{
    // FIXME: We skip the initialization step, which might invalidate some results, maybe we should have a specific handling here.
    auto fetches = m_fetches.take(registration.key());
    for (auto& fetch : borrow(fetches).values())
        fetch->abort();
    m_store->clearAllFetches(registration.key());
}

void BackgroundFetchEngine::retrieveRecordResponse(BackgroundFetchRecordIdentifier recordIdentifier, RetrieveRecordResponseCallback&& callback)
{
    RefPtr record = m_records.get(recordIdentifier);
    if (!record) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "Record not found"_s }));
        return;
    }
    record->retrieveResponse(m_store, WTF::move(callback));
}

void BackgroundFetchEngine::retrieveRecordResponseBody(BackgroundFetchRecordIdentifier recordIdentifier, RetrieveRecordResponseBodyCallback&& callback)
{
    RefPtr record = m_records.get(recordIdentifier);
    if (!record) {
        callback(makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, { }, "Record not found"_s }));
        return;
    }
    record->retrieveRecordResponseBody(m_store, WTF::move(callback));
}

void BackgroundFetchEngine::addFetchFromStore(std::span<const uint8_t> data, CompletionHandler<void(const ServiceWorkerRegistrationKey&, const String&)>&& callback)
{
    auto fetch = BackgroundFetch::createFromStore(data, Ref { *m_server }, m_store.get(), [weakThis = WeakPtr { *this }](auto& fetch) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->notifyBackgroundFetchUpdate(fetch);
    });
    if (!fetch) {
        RELEASE_LOG_ERROR(ServiceWorker, "BackgroundFetchEngine failed adding fetch entry as registration is missing");
        callback({ }, { });
        return;
    }

    callback(fetch->registrationKey(), fetch->identifier());

    auto& fetchMap = m_fetches.ensure(fetch->registrationKey(), [] {
        return FetchesMap();
    }).iterator->value;

    auto backgroundFetchIdentifier = fetch->identifier();
    ASSERT(!fetchMap.contains(backgroundFetchIdentifier));
    fetchMap.add(WTF::move(backgroundFetchIdentifier), fetch.releaseNonNull());
}

void BackgroundFetchEngine::abortBackgroundFetch(const ServiceWorkerRegistrationKey& key, const String& identifier)
{
    if (RefPtr registration = m_server ? Ref { *m_server }->getRegistration(key) : nullptr)
        abortBackgroundFetch(*registration, identifier, [](auto) { });
}

void BackgroundFetchEngine::pauseBackgroundFetch(const ServiceWorkerRegistrationKey& key, const String& identifier)
{
    RefPtr registration = m_server ? Ref { *m_server }->getRegistration(key) : nullptr;
    if (!registration)
        return;

    std::optional<Ref<BackgroundFetch>> fetch;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(key);
        if (iterator == fetches->end())
            return;
        fetch = iterator->value.getOptional(identifier);
    }
    if (!fetch)
        return;

    Ref protectedFetch = WTF::move(*fetch);
    protectedFetch->pause();
}

void BackgroundFetchEngine::resumeBackgroundFetch(const ServiceWorkerRegistrationKey& key, const String& identifier)
{
    RefPtr registration = m_server ? Ref { *m_server }->getRegistration(key) : nullptr;
    if (!registration)
        return;

    std::optional<Ref<BackgroundFetch>> fetch;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(key);
        if (iterator == fetches->end())
            return;
        fetch = iterator->value.getOptional(identifier);
    }
    if (!fetch)
        return;

    Ref protectedFetch = WTF::move(*fetch);
    protectedFetch->resume([server = m_server](auto& client, auto& request, auto responseDataSize, auto& origin) mutable {
        return server ? RefPtr { protect(server)->createBackgroundFetchRecordLoader(client, request, responseDataSize, origin) } : nullptr;
    });
}

void BackgroundFetchEngine::clickBackgroundFetch(const ServiceWorkerRegistrationKey& key, const String& backgroundFetchIdentifier)
{
    RefPtr server = m_server.get();
    RefPtr registration = m_server ? server->getRegistration(key) : nullptr;
    if (!registration)
        return;

    std::optional<Ref<BackgroundFetch>> fetch;
    {
        Borrow fetches { m_fetches };
        auto iterator = fetches->find(key);
        if (iterator == fetches->end())
            return;
        fetch = iterator->value.getOptional(backgroundFetchIdentifier);
    }
    if (!fetch)
        return;

    server->fireBackgroundFetchClickEvent(*registration, (*fetch)->information());
}

WeakPtr<BackgroundFetch> BackgroundFetchEngine::backgroundFetch(const ServiceWorkerRegistrationKey& key, const String& identifier) const
{
    Borrow fetches { m_fetches };
    auto iterator = fetches->find(key);
    if (iterator == fetches->end())
        return { };

    return iterator->value.get(identifier);
}

} // namespace WebCore
