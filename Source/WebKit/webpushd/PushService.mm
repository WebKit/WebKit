/*
 * Copyright (C) 2021-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "PushService.h"

#import "ApplePushServiceConnection.h"
#import "Logging.h"
#import "MockPushServiceConnection.h"
#import "WebPushDaemonConstants.h"
#import <Foundation/Foundation.h>
#import <WebCore/PushMessageCrypto.h>
#import <WebCore/SecurityOrigin.h>
#import <notify.h>
#import <pal/cocoa/SPIConstants.h>
#import <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/OSObjectPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/WorkQueue.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/spi/darwin/XPCSPI.h>
#import <wtf/text/Base64.h>
#import <wtf/text/MakeString.h>

#if HAVE(MOBILE_KEY_BAG)
#import <pal/spi/ios/MobileKeyBagSPI.h>
#endif

#if PLATFORM(IOS) || PLATFORM(VISION)
#import "UIKitSPI.h"
#endif

namespace WebPushD {
using namespace WebKit;
using namespace WebCore;

// The system has a limited number of push topics available. We don't want to monopolize all topics
// for ourselves, so let's limit ourselves to a reasonable amount of topics.
static constexpr size_t maxTopicCount = 64;

#if HAVE(APPLE_PUSH_SERVICE_URL_TOKEN_SUPPORT)

#if !HAVE(MOBILE_KEY_BAG)

static void performAfterFirstUnlock(Function<void()>&& function)
{
    function();
}

#else

static bool hasUnlockedAtLeastOnce()
{
    // This function returns -1 on error, 0 on if the device has never unlocked, or 1 if the device has unlocked at least once.
    return MKBDeviceUnlockedSinceBoot() == 1;
}

static void performAfterFirstUnlock(Function<void()>&& function)
{
    static NeverDestroyed<Vector<Function<void()>>> functions;
    static int notifyToken = NOTIFY_TOKEN_INVALID;

    RELEASE_ASSERT(RunLoop::isMain());

    auto runFunctions = []() {
        RELEASE_LOG(Push, "Device has unlocked. Running initialization.");

        for (auto& function : functions.get())
            WorkQueue::mainSingleton().dispatch(WTF::move(function));
        functions->clear();

        if (notifyToken != NOTIFY_TOKEN_INVALID) {
            notify_cancel(notifyToken);
            notifyToken = NOTIFY_TOKEN_INVALID;
        }
    };

    if (hasUnlockedAtLeastOnce()) {
        functions->append(WTF::move(function));
        runFunctions();
        return;
    }

    RELEASE_LOG(Push, "Device is locked. Delaying init until it unlocks for the first time.");

    if (notifyToken == NOTIFY_TOKEN_INVALID) {
        notify_register_dispatch(PAL::kMobileKeyBagLockStatusNotifyToken, &notifyToken, mainDispatchQueueSingleton(), ^(int token) {
            if (!notify_is_valid_token(token) || !hasUnlockedAtLeastOnce())
                return;
            runFunctions();
        });
    }

    functions->append(WTF::move(function));

    // Re-check the lock state after registering the notification. This covers the case where the
    // device unlocked in the time between the initial check and notification registration.
    if (hasUnlockedAtLeastOnce())
        runFunctions();
}

#endif

WTF_MAKE_TZONE_ALLOCATED_IMPL(PushService);

void PushService::create(StringImpl* incomingPushServiceName, StringImpl* databasePath, IncomingPushMessageHandler&& messageHandler, CompletionHandler<void(RefPtr<PushService>&&)>&& creationHandler)
{
    if (![APSConnection class]) {
        RELEASE_LOG_ERROR(Push, "Push service initialization failed because ApplePushService is unavailable");
        creationHandler(nullptr);
        return;
    }

    auto transaction = adoptOSObject(os_transaction_create("com.apple.webkit.webpushd.push-service-init"));

    // Create the connection ASAP so that we bootstrap_check_in to the service in a timely manner.
    auto connection = ApplePushServiceConnection::create(incomingPushServiceName);

    performAfterFirstUnlock([databasePath = RefPtr { databasePath }, transaction = WTF::move(transaction), connection = WTF::move(connection), messageHandler = WTF::move(messageHandler), creationHandler = WTF::move(creationHandler)]() mutable {
        PushDatabase::create(databasePath, [transaction, connection = WTF::move(connection), messageHandler = WTF::move(messageHandler), creationHandler = WTF::move(creationHandler)](auto&& databaseResult) mutable {
            if (!databaseResult) {
                RELEASE_LOG_ERROR(Push, "Push service initialization failed with database error");
                creationHandler(nullptr);
                return;
            }

            Ref service = adoptRef(*new PushService(WTF::move(connection), databaseResult.releaseNonNull(), WTF::move(messageHandler)));

            // Only provide the service object back to the caller after we've synced the topic lists in
            // the database with the PushServiceConnection/APSConnection. This ensures that we won't
            // service any calls to subscribe/unsubscribe/etc. until after the topic lists are up to
            // date, which APSConnection cares about.
            service->updateTopicLists([transaction, service = service.copyRef(), creationHandler = WTF::move(creationHandler)]() mutable {
                creationHandler(WTF::move(service));
            });
        });
    });
}

#else

void PushService::create(StringImpl*, StringImpl*, IncomingPushMessageHandler&&, CompletionHandler<void(RefPtr<PushService>&&)>&& creationHandler)
{
    creationHandler(nullptr);
}

#endif // HAVE(APPLE_PUSH_SERVICE_URL_TOKEN_SUPPORT)

void PushService::createMockService(IncomingPushMessageHandler&& messageHandler, CompletionHandler<void(RefPtr<PushService>&&)>&& creationHandler)
{
    PushDatabase::create(StringImpl::create(SQLiteDatabase::inMemoryPath()).ptr(), [messageHandler = WTF::move(messageHandler), creationHandler = WTF::move(creationHandler)](auto&& databaseResult) mutable {
        if (!databaseResult) {
            creationHandler(nullptr);
            return;
        }

        auto connection = MockPushServiceConnection::create();
        creationHandler(adoptRef(*new PushService(WTF::move(connection), databaseResult.releaseNonNull(), WTF::move(messageHandler))));
    });
}

PushService::PushService(Ref<PushServiceConnection>&& pushServiceConnection, Ref<PushDatabase>&& pushDatabase, IncomingPushMessageHandler&& incomingPushMessageHandler)
    : m_connection(WTF::move(pushServiceConnection))
    , m_database(WTF::move(pushDatabase))
    , m_incomingPushMessageHandler(WTF::move(incomingPushMessageHandler))
{
    RELEASE_ASSERT(m_incomingPushMessageHandler);

    Ref connection = m_connection;
    connection->startListeningForPublicToken([weakThis = WeakPtr { *this }](auto&& token) mutable {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->didReceivePublicToken(WTF::move(token));
    });

    connection->startListeningForPushMessages([weakThis = WeakPtr { *this }](NSString *topic, NSDictionary *userInfo) mutable {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->didReceivePushMessage(topic, userInfo);
    });
}

PushService::~PushService() = default;

static PushSubscriptionData makePushSubscriptionFromRecord(PushRecord&& record)
{
    return PushSubscriptionData {
        record.identifier,
        WTF::move(record.endpoint),
        WTF::move(record.expirationTime),
        WTF::move(record.serverVAPIDPublicKey),
        WTF::move(record.clientPublicKey),
        WTF::move(record.sharedAuthSecret)
    };
}

class PushServiceRequest : public AbstractRefCountedAndCanMakeWeakPtr<PushServiceRequest> {
public:
    virtual ~PushServiceRequest() = default;

    virtual ASCIILiteral description() const = 0;

    NODELETE const PushSubscriptionSetIdentifier& subscriptionSetIdentifier() const { return m_identifier; }
    NODELETE const RefPtr<StringImpl>& scope() const { return m_scope; };

    virtual void start() = 0;

    RefPtr<StringImpl> key() const { return makePushTopic(m_identifier, m_scope); }

protected:
    PushServiceRequest(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope)
        : m_identifier(identifier)
        , m_scope(scope)
        , m_service(service)
        , m_connection(service.connection())
        , m_database(service.database())
    {
    }

    NODELETE PushService& service() const { return m_service.get(); }
    NODELETE PushServiceConnection& connection() const { return m_connection.get(); }
    NODELETE PushDatabase& database() const { return m_database.get(); }

    virtual void finish() = 0;

    PushSubscriptionSetIdentifier m_identifier;
    RefPtr<StringImpl> m_scope;
    CompletionHandler<void(PushServiceRequest&)> m_completionHandler;

private:
    WeakRef<PushService> m_service;
    WeakRef<PushServiceConnection> m_connection;
    WeakRef<PushDatabase> m_database;
};

template<typename ResultType>
class PushServiceRequestImpl : public PushServiceRequest {
public:
    void start() final
    {
        if (isEmpty(m_identifier.bundleIdentifier) || isEmpty(m_scope)) {
            reject(WebCore::ExceptionData { WebCore::ExceptionCode::AbortError, "Invalid sender"_s });
            return;
        }
        
        RefPtr<StringImpl> transactionDescription = makeString("com.apple.webkit.webpushd:"_s, description(), ':', m_identifier.debugDescription(), ':', m_scope);
        m_transaction = adoptOSObject(os_transaction_create(makeUTF8CString(transactionDescription).legacyCStringPointer()));

        RELEASE_LOG(Push, "Started pushServiceRequest %{public}s (%p) for %{public}s, scope = %{sensitive}s", description().characters(), this, makeUTF8CString(m_identifier.debugDescription()), makeUTF8CString(m_scope));
        startInternal();
    }

protected:
    using ResultHandler = CompletionHandler<void(const std::expected<ResultType, WebCore::ExceptionData>&)>;

    PushServiceRequestImpl(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, ResultHandler&& resultHandler)
        : PushServiceRequest(service, identifier, scope)
        , m_resultHandler(WTF::move(resultHandler))
    {
    }
    virtual ~PushServiceRequestImpl() = default;

    virtual void startInternal() = 0;

    void fulfill(ResultType result)
    {
        bool hasResult = true;
        if constexpr (std::is_constructible_v<bool, ResultType>)
            hasResult = static_cast<bool>(result);

        RELEASE_LOG(Push, "Finished pushServiceRequest %{public}s (%p) with result (hasResult: %d) for %{public}s, scope = %{sensitive}s", description().characters(), this, hasResult, makeUTF8CString(m_identifier.debugDescription()), makeUTF8CString(m_scope));

        m_resultHandler(WTF::move(result));
        finish();
    }

    void reject(WebCore::ExceptionData&& data)
    {
        RELEASE_LOG(Push, "Finished pushServiceRequest %{public}s (%p) with exception for %{public}s, scope = %{sensitive}s", description().characters(), this, makeUTF8CString(m_identifier.debugDescription()), makeUTF8CString(m_scope));

        m_resultHandler(makeUnexpected(WTF::move(data)));
        finish();
    }

private:
    ResultHandler m_resultHandler;
    OSObjectPtr<os_transaction_t> m_transaction;
};

class GetSubscriptionRequest final : public PushServiceRequestImpl<std::optional<WebCore::PushSubscriptionData>>, public RefCounted<GetSubscriptionRequest> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(GetSubscriptionRequest);
public:
    static Ref<GetSubscriptionRequest> create(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, ResultHandler&& resultHandler)
    {
        return adoptRef(*new GetSubscriptionRequest(service, identifier, scope, WTF::move(resultHandler)));
    }

    virtual ~GetSubscriptionRequest() = default;

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    GetSubscriptionRequest(PushService&, const PushSubscriptionSetIdentifier&, StringImpl* scope, ResultHandler&&);

    ASCIILiteral description() const final { return "GetSubscriptionRequest"_s; }
    void startInternal() final;
    void finish() final { protect(service())->didCompleteGetSubscriptionRequest(*this); }
};

GetSubscriptionRequest::GetSubscriptionRequest(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, ResultHandler&& resultHandler)
    : PushServiceRequestImpl(service, identifier, scope, WTF::move(resultHandler))
{
}

// Implements the webpushd side of PushManager.getSubscription.
void GetSubscriptionRequest::startInternal()
{
    protect(database())->getRecordBySubscriptionSetAndScope(m_identifier, m_scope, [weakThis = WeakPtr { *this }](auto&& result) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (!result) {
            protectedThis->fulfill(std::optional<WebCore::PushSubscriptionData> { });
            return;
        }

        protectedThis->fulfill(makePushSubscriptionFromRecord(WTF::move(*result)));
    });
}

class SubscribeRequest final : public PushServiceRequestImpl<WebCore::PushSubscriptionData>, public RefCounted<SubscribeRequest> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(SubscribeRequest);
public:
    static Ref<SubscribeRequest> create(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, const Vector<uint8_t>& vapidPublicKey, ResultHandler&& resultHandler)
    {
        return adoptRef(*new SubscribeRequest(service, identifier, scope, vapidPublicKey, WTF::move(resultHandler)));
    }

    virtual ~SubscribeRequest() = default;

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    SubscribeRequest(PushService&, const PushSubscriptionSetIdentifier&, StringImpl* scope, const Vector<uint8_t>& vapidPublicKey, ResultHandler&&);

    ASCIILiteral description() const final { return "SubscribeRequest"_s; }
    void startInternal() final { startImpl(IsRetry::No); }
    void finish() final { protect(service())->didCompleteSubscribeRequest(*this); }

    enum class IsRetry : bool { No, Yes };
    void startImpl(IsRetry);
    void attemptToRecoverFromTopicAlreadyInFilterError(RefPtr<StringImpl>&&);
    Vector<uint8_t> m_vapidPublicKey;
};

SubscribeRequest::SubscribeRequest(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, const Vector<uint8_t>& vapidPublicKey, ResultHandler&& resultHandler)
    : PushServiceRequestImpl(service, identifier, scope, WTF::move(resultHandler))
    , m_vapidPublicKey(vapidPublicKey)
{
}

// Implements the webpushd side of PushManager.subscribe().
void SubscribeRequest::startImpl(IsRetry isRetry)
{
    protect(database())->getRecordBySubscriptionSetAndScope(m_identifier, m_scope, [weakThis = WeakPtr { *this }, isRetry](auto&& result) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (result) {
            if (protectedThis->m_vapidPublicKey != result->serverVAPIDPublicKey)
                protectedThis->reject(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, "Provided applicationServerKey does not match the key in the existing subscription."_s });
            else
                protectedThis->fulfill(makePushSubscriptionFromRecord(WTF::move(*result)));
            return;
        }

        auto topic = makePushTopic(protectedThis->m_identifier, protectedThis->m_scope);
        protect(protectedThis->connection())->subscribe(topic, protectedThis->m_vapidPublicKey, [weakThis, isRetry, topic](NSString *endpoint, NSError *error) mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            if (error) {
#if !HAVE(APPLE_PUSH_SERVICE_URL_TOKEN_SUPPORT)
                UNUSED_PARAM(isRetry);
#else
                // FIXME: use pointer comparison once APSURLTokenErrorDomain is externed.
                if (isRetry == IsRetry::No && [error.domain isEqualToString:@"APSURLTokenErrorDomain"] && error.code == APSURLTokenErrorCodeTopicAlreadyInFilter) {
                    protectedThis->attemptToRecoverFromTopicAlreadyInFilterError(WTF::move(topic));
                    return;
                }
#endif

                RELEASE_LOG_ERROR(Push, "PushManager.subscribe(%{public}s, scope: %{sensitive}s) failed with domain: %{public}s code: %lld)", makeUTF8CString(protectedThis->m_identifier.debugDescription()), makeUTF8CString(protectedThis->m_scope), error.domain.UTF8String, static_cast<int64_t>(error.code));
                protectedThis->reject(WebCore::ExceptionData { WebCore::ExceptionCode::AbortError, "Failed due to internal service error"_s });
                return;
            }

            auto clientKeys = protect(protectedThis->service().connection())->generateClientKeys();
            IGNORE_CLANG_WARNINGS_BEGIN("missing-designated-field-initializers")
            PushRecord record {
                .subscriptionSetIdentifier = protectedThis->m_identifier,
                .securityOrigin = SecurityOrigin::createFromString(protectedThis->m_scope)->data().toString(),
                .scope = protectedThis->m_scope,
                .endpoint = StringImpl::create(endpoint),
                .topic = WTF::move(topic),
                .serverVAPIDPublicKey = protectedThis->m_vapidPublicKey,
                .clientPublicKey = WTF::move(clientKeys.clientP256DHKeyPair.publicKey),
                .clientPrivateKey = WTF::move(clientKeys.clientP256DHKeyPair.privateKey),
                .sharedAuthSecret = WTF::move(clientKeys.sharedAuthSecret)
            };
            IGNORE_CLANG_WARNINGS_END

            protect(protectedThis->database())->insertRecord(record, [weakThis](auto&& result) mutable {
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis)
                    return;

                if (!result) {
                    RELEASE_LOG_ERROR(Push, "PushManager.subscribe(%{public}s, scope: %{sensitive}s) failed with database error", makeUTF8CString(protectedThis->m_identifier.debugDescription()), makeUTF8CString(protectedThis->m_scope));
                    protectedThis->reject(WebCore::ExceptionData { WebCore::ExceptionCode::AbortError, "Failed due to internal database error"_s });
                    return;
                }

                protect(protectedThis->service())->updateTopicLists([weakThis, record = WTF::move(*result)]() mutable {
                    if (RefPtr protectedThis = weakThis.get())
                        protectedThis->fulfill(makePushSubscriptionFromRecord(WTF::move(record)));
                });
            });
        });
    });
}

// Tries to recover from a topic being moved to the global paused filter (rdar://88139330).
void SubscribeRequest::attemptToRecoverFromTopicAlreadyInFilterError(RefPtr<StringImpl>&& topic)
{
#if !HAVE(APPLE_PUSH_SERVICE_URL_TOKEN_SUPPORT)
    UNUSED_PARAM(topic);
#else
    WorkQueue::mainSingleton().dispatch([weakThis = WeakPtr { *this }, topic = WTF::move(topic)]() mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        // This takes ownership of the paused topic and tells apsd to forget about the topic.
        Ref connection = protectedThis->connection();
        auto originalTopics = connection->ignoredTopics();
        auto augmentedTopics = originalTopics;
        augmentedTopics.append(topic);
        connection->setIgnoredTopics(WTF::move(augmentedTopics));
        connection->setIgnoredTopics(WTF::move(originalTopics));

        WorkQueue::mainSingleton().dispatch([weakThis = WTF::move(weakThis)]() mutable {
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->startImpl(IsRetry::Yes);
        });
    });
#endif
}

class UnsubscribeRequest final : public PushServiceRequestImpl<bool>, public RefCounted<UnsubscribeRequest> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(UnsubscribeRequest);
public:
    static Ref<UnsubscribeRequest> create(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, std::optional<PushSubscriptionIdentifier> subscriptionIdentifier, ResultHandler&& resultHandler)
    {
        return adoptRef(*new UnsubscribeRequest(service, identifier, scope, subscriptionIdentifier, WTF::move(resultHandler)));
    }

    virtual ~UnsubscribeRequest() = default;

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    UnsubscribeRequest(PushService&, const PushSubscriptionSetIdentifier&, StringImpl* scope, std::optional<PushSubscriptionIdentifier>, ResultHandler&&);

    ASCIILiteral description() const final { return "UnsubscribeRequest"_s; }
    void startInternal() final;
    void finish() final { protect(service())->didCompleteUnsubscribeRequest(*this); }

    std::optional<PushSubscriptionIdentifier> m_subscriptionIdentifier;
};

UnsubscribeRequest::UnsubscribeRequest(PushService& service, const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, std::optional<PushSubscriptionIdentifier> subscriptionIdentifier, ResultHandler&& resultHandler)
    : PushServiceRequestImpl(service, identifier, scope, WTF::move(resultHandler))
    , m_subscriptionIdentifier(subscriptionIdentifier)
{
}

// Implements the webpushd side of PushSubscription.unsubscribe.
void UnsubscribeRequest::startInternal()
{
    protect(database())->getRecordBySubscriptionSetAndScope(m_identifier, m_scope, [weakThis = WeakPtr { *this }](auto&& result) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (!result || (protectedThis->m_subscriptionIdentifier && *protectedThis->m_subscriptionIdentifier != result->identifier)) {
            protectedThis->fulfill(false);
            return;
        }
        
        protect(protectedThis->database())->removeRecordByIdentifier(*result->identifier, [weakThis = WTF::move(weakThis), serverVAPIDPublicKey = result->serverVAPIDPublicKey](bool removed) mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            if (!removed) {
                protectedThis->fulfill(false);
                return;
            }

            // FIXME: support partial topic list updates.
            protect(protectedThis->service())->updateTopicLists([weakThis]() mutable {
                if (RefPtr protectedThis = weakThis.get())
                    protectedThis->fulfill(true);
            });

            auto topic = makePushTopic(protectedThis->m_identifier, protectedThis->m_scope);
            protect(protectedThis->connection())->unsubscribe(topic, serverVAPIDPublicKey, [weakThis = WTF::move(weakThis)](bool unsubscribed, NSError *error) mutable {
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis)
                    return;

                RELEASE_LOG_ERROR_IF(!unsubscribed, Push, "PushSubscription.unsubscribe(%{public}s scope: %{sensitive}s) failed with domain: %{public}s code: %lld)", makeUTF8CString(protectedThis->m_identifier.debugDescription()), makeUTF8CString(protectedThis->m_scope), error.domain.UTF8String ?: "none", static_cast<int64_t>(error.code));
            });
        });
    });
}

// Only allow one request per (bundleIdentifier, dataStoreIdentifier, scope) to proceed at once. For
// instance, if a given page calls PushManager.subscribe() twice in a row, the second subscribe call
// won't start until the first one completes.
void PushService::enqueuePushServiceRequest(PushServiceRequestMap& map, Ref<PushServiceRequest>&& request)
{
    auto addResult = map.ensure(request->key(), []() {
        return Deque<Ref<PushServiceRequest>> { };
    });

    auto& queue = addResult.iterator->value;

    RELEASE_LOG(Push, "Enqueuing PushServiceRequest %p (current queue size: %zu)", request.ptr(), queue.size());
    queue.append(request);

    if (addResult.isNewEntry)
        request->start();
}

void PushService::finishedPushServiceRequest(PushServiceRequestMap& map, PushServiceRequest& request)
{
    auto requestQueueIt = map.find(request.key());

    RELEASE_ASSERT(requestQueueIt != map.end());
    auto& requestQueue = requestQueueIt->value;
    RELEASE_ASSERT(requestQueue.size() > 0);
    auto currentRequest = requestQueue.takeFirst();
    RELEASE_ASSERT(currentRequest.ptr() == &request);

    RefPtr<PushServiceRequest> nextRequest;
    if (!requestQueue.size())
        map.remove(requestQueueIt);
    else
        nextRequest = requestQueue.first().copyRef();

    // Even if there's no next request to start, hold on to currentRequest until the next turn of the run loop since we're in the middle of executing the finish() member function of currentRequest.
    WorkQueue::mainSingleton().dispatch([currentRequest = WTF::move(currentRequest), nextRequest = WTF::move(nextRequest)] {
        if (nextRequest)
            nextRequest->start();
    });
}

void PushService::getSubscription(const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, CompletionHandler<void(const std::expected<std::optional<WebCore::PushSubscriptionData>, WebCore::ExceptionData>&)>&& completionHandler)
{
    if (isEmpty(identifier.bundleIdentifier) || isEmpty(scope)) {
        RELEASE_LOG_ERROR(Push, "Ignoring getSubscription request with bundleIdentifier (empty = %d) and scope (empty = %d)", isEmpty(identifier.bundleIdentifier), isEmpty(scope));
        completionHandler(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::AbortError, "Invalid sender"_s }));
        return;
    }

    enqueuePushServiceRequest(m_getSubscriptionRequests, GetSubscriptionRequest::create(*this, identifier, scope, WTF::move(completionHandler)));
}

void PushService::didCompleteGetSubscriptionRequest(GetSubscriptionRequest& request)
{
    finishedPushServiceRequest(m_getSubscriptionRequests, request);
}

void PushService::subscribe(const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, const Vector<uint8_t>& vapidPublicKey, CompletionHandler<void(const std::expected<WebCore::PushSubscriptionData, WebCore::ExceptionData>&)>&& completionHandler)
{
    if (isEmpty(identifier.bundleIdentifier) || isEmpty(scope)) {
        RELEASE_LOG_ERROR(Push, "Ignoring subscribe request with bundleIdentifier (empty = %d) and scope (empty = %d)", isEmpty(identifier.bundleIdentifier), isEmpty(scope));
        completionHandler(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::AbortError, "Invalid sender"_s }));
        return;
    }

    if (m_topicCount >= maxTopicCount) {
        RELEASE_LOG_ERROR(Push, "Subscribe request from %{public}s and scope %{sensitive}s failed: reached max push topic count", makeUTF8CString(identifier.debugDescription()), makeUTF8CString(scope));
        return completionHandler(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::NotAllowedError, "Reached maximum push subscription count"_s }));
    }

    enqueuePushServiceRequest(m_subscribeRequests, SubscribeRequest::create(*this, identifier, scope, vapidPublicKey, WTF::move(completionHandler)));
}

void PushService::didCompleteSubscribeRequest(SubscribeRequest& request)
{
    finishedPushServiceRequest(m_subscribeRequests, request);
}

void PushService::unsubscribe(const PushSubscriptionSetIdentifier& identifier, StringImpl* scope, std::optional<PushSubscriptionIdentifier> subscriptionIdentifier, CompletionHandler<void(const std::expected<bool, WebCore::ExceptionData>&)>&& completionHandler)
{
    if (isEmpty(identifier.bundleIdentifier) || isEmpty(scope)) {
        RELEASE_LOG_ERROR(Push, "Ignoring unsubscribe request with bundleIdentifier (empty = %d) and scope (empty = %d)", isEmpty(identifier.bundleIdentifier), isEmpty(scope));
        completionHandler(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::AbortError, "Invalid sender"_s }));
        return;
    }

    enqueuePushServiceRequest(m_unsubscribeRequests, UnsubscribeRequest::create(*this, identifier, scope, subscriptionIdentifier, WTF::move(completionHandler)));
}

void PushService::didCompleteUnsubscribeRequest(UnsubscribeRequest& request)
{
    finishedPushServiceRequest(m_unsubscribeRequests, request);
}

void PushService::incrementSilentPushCount(const PushSubscriptionSetIdentifier& identifier, StringImpl* securityOrigin, CompletionHandler<void(unsigned)>&& handler)
{
    if (isEmpty(identifier.bundleIdentifier) || isEmpty(securityOrigin)) {
        RELEASE_LOG_ERROR(Push, "Ignoring incrementSilentPushCount request with bundleIdentifier (empty = %d) and securityOrigin (empty = %d)", isEmpty(identifier.bundleIdentifier), isEmpty(securityOrigin));
        handler(0);
        return;
    }

    m_database->incrementSilentPushCount(identifier, securityOrigin, [weakThis = WeakPtr { *this }, identifier, securityOrigin = RefPtr { securityOrigin }, handler = WTF::move(handler)](unsigned silentPushCount) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return handler(0);

        if (silentPushCount < WebKit::WebPushD::maxSilentPushCount) {
            handler(silentPushCount);
            return;
        }

        RELEASE_LOG(Push, "Removing all subscriptions associated with %{public}s %{sensitive}s since it processed %u silent pushes", makeUTF8CString(identifier.debugDescription()), makeUTF8CString(securityOrigin), silentPushCount);

        protectedThis->removeRecordsImpl(identifier, securityOrigin, [handler = WTF::move(handler), silentPushCount](auto&&) mutable {
            handler(silentPushCount);
        });
    });
}

void PushService::setPushesEnabledForSubscriptionSetAndOrigin(const PushSubscriptionSetIdentifier& identifier, StringImpl* securityOrigin, bool enabled, CompletionHandler<void()>&& handler)
{
    if (isEmpty(identifier.bundleIdentifier) || isEmpty(securityOrigin)) {
        RELEASE_LOG_ERROR(Push, "Ignoring setPushesEnabledForBundleIdentifierAndOrigin request with bundleIdentifier (empty = %d) and securityOrigin (empty = %d)", isEmpty(identifier.bundleIdentifier), isEmpty(securityOrigin));
        return handler();
    }

    m_database->setPushesEnabledForOrigin(identifier, securityOrigin, enabled, [weakThis = WeakPtr { *this }, handler = WTF::move(handler)](bool recordsChanged) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !recordsChanged)
            return handler();
        protectedThis->updateTopicLists(WTF::move(handler));
    });
}

void PushService::removeRecordsForSubscriptionSet(const PushSubscriptionSetIdentifier& identifier, CompletionHandler<void(unsigned)>&& handler)
{
    RELEASE_LOG(Push, "Removing push subscriptions associated with %{public}s", makeUTF8CString(identifier.debugDescription()));
    removeRecordsImpl(identifier, std::nullopt, WTF::move(handler));
}

void PushService::removeRecordsForSubscriptionSetAndOrigin(const PushSubscriptionSetIdentifier& identifier, StringImpl* securityOrigin, CompletionHandler<void(unsigned)>&& handler)
{
    RELEASE_LOG(Push, "Removing push subscriptions associated with %{public}s %{sensitive}s", makeUTF8CString(identifier.debugDescription()), makeUTF8CString(securityOrigin));
    removeRecordsImpl(identifier, securityOrigin, WTF::move(handler));
}

void PushService::removeRecordsImpl(const PushSubscriptionSetIdentifier& identifier, const std::optional<RefPtr<StringImpl>>& securityOrigin, CompletionHandler<void(unsigned)>&& handler)
{
    if (isEmpty(identifier.bundleIdentifier) || (securityOrigin && isEmpty(*securityOrigin))) {
        RELEASE_LOG_ERROR(Push, "Ignoring removeRecordsImpl request with bundleIdentifier (empty = %d) and securityOrigin (empty = %d)", isEmpty(identifier.bundleIdentifier), securityOrigin && isEmpty(*securityOrigin));
        handler(0);
        return;
    }

    auto removedRecordsHandler = [weakThis = WeakPtr { *this }, identifier, securityOrigin, handler = WTF::move(handler)](Vector<RemovedPushRecord>&& removedRecordsMoveIn) mutable {
        const auto removedRecords = WTF::move(removedRecordsMoveIn);
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return handler(removedRecords.size());

        Ref connection = protectedThis->connection();
        for (auto& record : removedRecords) {
            connection->unsubscribe(RefPtr<StringImpl> { record.topic }, record.serverVAPIDPublicKey, [topic = record.topic](bool unsubscribed, NSError* error) {
                RELEASE_LOG_ERROR_IF(!unsubscribed, Push, "removeRecordsImpl couldn't remove subscription for topic %{sensitive}s: %{public}s code: %lld)", makeUTF8CString(topic), error.domain.UTF8String ?: "none", static_cast<int64_t>(error.code));
            });
        }

        protectedThis->updateTopicLists([count = removedRecords.size(), handler = WTF::move(handler)]() mutable {
            handler(count);
        });
    };

    if (securityOrigin)
        m_database->removeRecordsBySubscriptionSetAndSecurityOrigin(identifier, *securityOrigin, WTF::move(removedRecordsHandler));
    else
        m_database->removeRecordsBySubscriptionSet(identifier, WTF::move(removedRecordsHandler));
}

void PushService::removeRecordsForBundleIdentifierAndDataStore(StringImpl* bundleIdentifier, const std::optional<WTF::UUID>& dataStoreIdentifier, CompletionHandler<void(unsigned)>&& handler)
{
    RELEASE_LOG(Push, "Removing push subscriptions associated with %{public}s | ds: %{public}s", makeUTF8CString(bundleIdentifier), dataStoreIdentifier ? makeUTF8CString(dataStoreIdentifier->toString()) : UTF8CString { "default"_s });
    m_database->removeRecordsByBundleIdentifierAndDataStore(bundleIdentifier, dataStoreIdentifier, [weakThis = WeakPtr { *this }, handler = WTF::move(handler)](auto&& removedRecords) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return handler(removedRecords.size());

        Ref connection = protectedThis->connection();
        for (auto& record : borrow(removedRecords)) {
            connection->unsubscribe(RefPtr<StringImpl> { record.topic }, record.serverVAPIDPublicKey, [topic = record.topic](bool unsubscribed, NSError* error) {
                RELEASE_LOG_ERROR_IF(!unsubscribed, Push, "removeRecordsImpl couldn't remove subscription for topic %{sensitive}s: %{public}s code: %lld)", makeUTF8CString(topic), error.domain.UTF8String ?: "none", static_cast<int64_t>(error.code));
            });
        }

        protectedThis->updateTopicLists([count = removedRecords.size(), handler = WTF::move(handler)]() mutable {
            handler(count);
        });
    });
}

void PushService::getAllPushSubscriptionOrigins(CompletionHandler<void(Vector<WebCore::SecurityOriginData>&&)>&& handler)
{
    m_database->getAllPushSubscriptionOrigins([handler = WTF::move(handler)](Vector<RefPtr<StringImpl>>&& originStrings) mutable {
        auto origins = WTF::compactMap(WTF::move(originStrings), [](RefPtr<StringImpl>&& originString) -> std::optional<WebCore::SecurityOriginData> {
            auto origin = WebCore::SecurityOriginData::fromURL(URL { WTF::move(originString) });
            if (origin.isNull() || origin.isOpaque())
                return std::nullopt;
            return origin;
        });
        handler(WTF::move(origins));
    });
}

#if PLATFORM(IOS)

void PushService::updateSubscriptionSetState(StringImpl* allowedBundleIdentifier, const HashSet<RefPtr<StringImpl>>& installedWebClipIdentifiers, CompletionHandler<void()>&& completionHandler)
{
    m_database->getPushSubscriptionSetRecords([weakThis = WeakPtr { *this }, allowedBundleIdentifier = RefPtr { allowedBundleIdentifier }, installedWebClipIdentifiers, completionHandler = WTF::move(completionHandler)](auto&& records) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completionHandler();

        HashSet<PushSubscriptionSetIdentifier> identifiersToRemove;

        for (const auto& record : borrow(records)) {
            auto bundleIdentifier = record.identifier.bundleIdentifier;
            auto webClipIdentifier = record.identifier.pushPartition;
            if (!equal(bundleIdentifier, allowedBundleIdentifier) || !installedWebClipIdentifiers.contains(webClipIdentifier))
                identifiersToRemove.add(record.identifier);
        }

        if (identifiersToRemove.isEmpty()) {
            RELEASE_LOG(Push, "All push subscriptions are associated with existing web clips");
            return completionHandler();
        }

        Ref aggregator = MainRunLoopCallbackAggregator::create([weakThis, completionHandler = WTF::move(completionHandler)]() mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return completionHandler();

            // Set the APS topics filter again so that the topics we just unsubscribed from are no longer in the filter.
            protectedThis->updateTopicLists(WTF::move(completionHandler));
        });

        Ref database = protectedThis->m_database;
        for (const auto& identifier : identifiersToRemove) {
            RELEASE_LOG(Push, "No web clip matching push subscription set identifier %{public}s; removing", makeUTF8CString(identifier.debugDescription()));
            database->removeRecordsBySubscriptionSet(identifier, [weakThis, aggregator](auto&& records) {
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis)
                    return;

                Ref connection = protectedThis->connection();
                for (auto& record : borrow(records)) {
                    connection->unsubscribe(RefPtr<StringImpl> { record.topic }, record.serverVAPIDPublicKey, [topic = record.topic](bool unsubscribed, NSError* error) {
                        RELEASE_LOG_ERROR_IF(!unsubscribed, Push, "couldn't remove subscription for topic %{sensitive}s: %{public}s code: %lld)", makeUTF8CString(topic), error.domain.UTF8String ?: "none", static_cast<int64_t>(error.code));
                    });
                }
            });
        }
    });
}

#endif

void PushService::updateTopicLists(CompletionHandler<void()>&& completionHandler)
{
    m_database->getTopics([weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)](auto&& topics) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completionHandler();

        PushServiceConnection::TopicLists topicLists;
        topicLists.enabledTopics = WTF::move(topics.enabledTopics);
        topicLists.ignoredTopics = WTF::move(topics.ignoredTopics);
        protectedThis->m_topicCount = topicLists.enabledTopics.size() + topicLists.ignoredTopics.size();
        protectedThis->m_connection->setTopicLists(WTF::move(topicLists));
        completionHandler();
    });
}

enum class ContentEncoding {
    Empty,
    AESGCM,
    AES128GCM
};

struct RawPushMessage {
    RefPtr<StringImpl> topic;
    ContentEncoding encoding;

    // Only set if encoding is not ContentEncoding::Empty.
    Vector<uint8_t> encryptedPayload;

    // Only set if encoding is ContentEncoding::AESGCM.
    Vector<uint8_t> serverPublicKey;
    Vector<uint8_t> salt;
};

static std::optional<Vector<uint8_t>> base64URLDecode(NSString *string)
{
    RefPtr<StringImpl> coreString = StringImpl::create(string);
    return WTF::base64URLDecode(coreString);
}

static std::optional<Vector<uint8_t>> base64Decode(NSString *string)
{
    RefPtr<StringImpl> coreString = StringImpl::create(string);
    return WTF::base64Decode(coreString);
}

static std::optional<RawPushMessage> makeRawPushMessage(NSString *topic, NSDictionary* userInfo)
{
    RawPushMessage message;

    @autoreleasepool {
        message.topic = StringImpl::create(topic);
        RetainPtr contentEncoding = dynamic_objc_cast<NSString>(userInfo[@"content_encoding"]);
        RetainPtr payloadBase64 = dynamic_objc_cast<NSString>(userInfo[@"payload"]);

        if (!contentEncoding.get().length || !payloadBase64.get().length) {
            message.encoding = ContentEncoding::Empty;
            return message;
        }

        if ([contentEncoding isEqualToString:@"aes128gcm"])
            message.encoding = ContentEncoding::AES128GCM;
        else if ([contentEncoding isEqualToString:@"aesgcm"]) {
            message.encoding = ContentEncoding::AESGCM;

            RetainPtr serverPublicKeyBase64URL = dynamic_objc_cast<NSString>(userInfo[@"as_publickey"]);
            RetainPtr saltBase64URL = dynamic_objc_cast<NSString>(userInfo[@"as_salt"]);
            if (!serverPublicKeyBase64URL || !saltBase64URL) {
                RELEASE_LOG_ERROR(Push, "Dropping aesgcm-encrypted push without required server key and salt");
                return std::nullopt;
            }

            auto serverPublicKey = base64URLDecode(serverPublicKeyBase64URL.get());
            auto salt = base64URLDecode(saltBase64URL.get());
            if (!serverPublicKey || !salt) {
                RELEASE_LOG_ERROR(Push, "Dropping aesgcm-encrypted push with improperly encoded server key and salt");
                return std::nullopt;
            }

            message.serverPublicKey = WTF::move(*serverPublicKey);
            message.salt = WTF::move(*salt);
        } else {
            RELEASE_LOG_ERROR(Push, "Dropping push with unknown content encoding: %{public}s", contentEncoding.get().UTF8String);
            return std::nullopt;
        }

        auto payload = base64Decode(payloadBase64.get());
        if (!payload) {
            RELEASE_LOG_ERROR(Push, "Dropping push with improperly encoded payload");
            return std::nullopt;
        }
        message.encryptedPayload = WTF::move(*payload);
    }

    return message;
}

void PushService::setPublicTokenForTesting(Vector<uint8_t>&& token)
{
    m_connection->setPublicTokenForTesting(WTF::move(token));
}

void PushService::didReceivePublicToken(Vector<uint8_t>&& tokenMoveIn)
{
    const auto token = WTF::move(tokenMoveIn);
    m_database->updatePublicToken(token, [weakThis = WeakPtr { *this }](auto result) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (result == PushDatabase::PublicTokenChanged::No) {
            RELEASE_LOG(Push, "Received expected public token");
            return;
        }

        RELEASE_LOG_ERROR(Push, "Public token changed; invalidated all existing push subscriptions");
        protectedThis->updateTopicLists([]() { });
    });
}

void PushService::didReceivePushMessage(NSString* topic, NSDictionary* userInfo, CompletionHandler<void()>&& completionHandler)
{
    auto transaction = adoptOSObject(os_transaction_create("com.apple.webkit.webpushd.push-service.incoming-push"));

    auto messageResult = makeRawPushMessage(topic, userInfo);
    if (!messageResult)
        return;

    m_database->getRecordByTopic(StringImpl::create(topic).get(), [weakThis = WeakPtr { *this }, message = WTF::move(*messageResult), completionHandler = WTF::move(completionHandler), transaction = WTF::move(transaction)](auto&& recordResult) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completionHandler();

        if (!recordResult) {
            RELEASE_LOG_ERROR(Push, "Dropping incoming push sent to unknown topic: %{sensitive}s", makeUTF8CString(message.topic));
            completionHandler();
            return;
        }
        auto record = WTF::move(*recordResult);

        if (message.encoding == ContentEncoding::Empty) {
            protectedThis->m_incomingPushMessageHandler(record.subscriptionSetIdentifier, WebKit::WebPushMessage { { }, record.subscriptionSetIdentifier.pushPartition, URL { record.scope }, { } });
            completionHandler();
            return;
        }

        PushCrypto::ClientKeys clientKeys {
            { WTF::move(record.clientPublicKey), WTF::move(record.clientPrivateKey) },
            WTF::move(record.sharedAuthSecret)
        };

        Borrow borrowedEncryptedPayload = message.encryptedPayload;
        std::optional<Vector<uint8_t>> decryptedPayload;
        if (message.encoding == ContentEncoding::AES128GCM)
            decryptedPayload = decryptAES128GCMPayload(clientKeys, borrowedEncryptedPayload);
        else if (message.encoding == ContentEncoding::AESGCM)
            decryptedPayload = decryptAESGCMPayload(clientKeys, borrow(message.serverPublicKey), borrow(message.salt), borrowedEncryptedPayload);

        if (!decryptedPayload) {
            RELEASE_LOG_ERROR(Push, "Dropping incoming push due to decryption error for topic %{sensitive}s", makeUTF8CString(message.topic));
            completionHandler();
            return;
        }

        RELEASE_LOG(Push, "Decoded incoming push message for %{public}s %{sensitive}s", makeUTF8CString(record.subscriptionSetIdentifier.debugDescription()), makeUTF8CString(record.scope));

        protectedThis->m_incomingPushMessageHandler(record.subscriptionSetIdentifier, WebKit::WebPushMessage { WTF::move(*decryptedPayload), record.subscriptionSetIdentifier.pushPartition, URL { record.scope }, { } });
        completionHandler();
    });
}

} // namespace WebPushD
