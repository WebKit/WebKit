/*
 * Copyright (C) 2012-2026 Apple Inc. All rights reserved.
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
#include "NetworkConnectionToWebProcess.h"

#include "BlobDataFileReferenceWithSandboxExtension.h"
#include "LogInitialization.h"
#include "Logging.h"
#include "NetworkBroadcastChannelRegistry.h"
#include "NetworkBroadcastChannelRegistryMessages.h"
#include "NetworkCache.h"
#include "NetworkConnectionToWebProcessMessages.h"
#include "NetworkLoad.h"
#include "NetworkLoadScheduler.h"
#include "NetworkMDNSRegisterMessages.h"
#include "NetworkOriginAccessPatterns.h"
#include "NetworkProcess.h"
#include "NetworkProcessConnectionMessages.h"
#include "NetworkProcessConnectionParameters.h"
#include "NetworkProcessMessages.h"
#include "NetworkProcessProxyMessages.h"
#include "NetworkRTCMonitorMessages.h"
#include "NetworkRTCProviderMessages.h"
#include "NetworkResourceLoadParameters.h"
#include "NetworkResourceLoader.h"
#include "NetworkResourceLoaderMessages.h"
#include "NetworkSchemeRegistry.h"
#include "NetworkScriptSourceProfiler.h"
#include "NetworkSession.h"
#include "NetworkSocketChannel.h"
#include "NetworkSocketChannelMessages.h"
#include "NetworkStorageManager.h"
#include "NetworkStorageSession.h"
#include "NetworkTransportSession.h"
#include "NetworkTransportSessionMessages.h"
#include "NetworkValidationProcedures.h"
#include "NotificationManagerMessageHandlerMessages.h"
#include "PreconnectRequest.h"
#include "PreconnectTask.h"
#include "RTCDataChannelRemoteManagerProxy.h"
#include "RemoteWorkerType.h"
#include "SecurityFlags.h"
#include "ServiceWorkerFetchTaskMessages.h"
#include "WebErrors.h"
#include "WebPreferencesDefaultValues.h"
#include "WebProcessMessages.h"
#include "WebProcessPoolMessages.h"
#include "WebResourceLoadStatisticsStore.h"
#include "WebSWServerConnection.h"
#include "WebSWServerConnectionMessages.h"
#include "WebSWServerToContextConnection.h"
#include "WebSWServerToContextConnectionMessages.h"
#include "WebSharedWorkerServer.h"
#include "WebSharedWorkerServerConnection.h"
#include "WebSharedWorkerServerConnectionMessages.h"
#include "WebSharedWorkerServerToContextConnection.h"
#include "WebSharedWorkerServerToContextConnectionMessages.h"
#include "WebsiteDataStoreParameters.h"
#include <WebCore/BlobURL.h>
#include <WebCore/CacheValidation.h>
#include <WebCore/ClientOrigin.h>
#include <WebCore/Cookie.h>
#include <WebCore/CookieJar.h>
#include <WebCore/CookieStoreGetOptions.h>
#include <WebCore/CrossOriginEmbedderPolicy.h>
#include <WebCore/DeprecatedGlobalSettings.h>
#include <WebCore/DocumentStorageAccess.h>
#include <WebCore/HTTPCookieAcceptPolicy.h>
#include <WebCore/LogInitialization.h>
#include <WebCore/LoginStatus.h>
#include <WebCore/NetworkClientSettings.h>
#include <WebCore/Quirks.h>
#include <WebCore/ResourceError.h>
#include <WebCore/ResourceLoadObserver.h>
#include <WebCore/ResourceLoadStatistics.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SameSiteInfo.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/SecurityPolicy.h>
#include <WebCore/SerializedScriptValue.h>
#include <WebCore/StorageAccessQuirks.h>
#include <WebCore/WebTransportHeaderValidation.h>
#include <optional>
#include <wtf/Borrow.h>
#include <wtf/HashSet.h>
#include <wtf/LogInitialization.h>

#if PLATFORM(COCOA)
#include <wtf/FileSystem.h>
#include <wtf/OSObjectPtr.h>
#include <wtf/spi/darwin/SandboxSPI.h>
#endif

#if ENABLE(APPLE_PAY_REMOTE_UI)
#include "WebPaymentCoordinatorProxyMessages.h"
#endif

#if ENABLE(LEGACY_CUSTOM_PROTOCOL_MANAGER)
#include "LegacyCustomProtocolManager.h"
#endif

#if ENABLE(IPC_TESTING_API)
#include "IPCTesterMessages.h"
#endif

#if ENABLE(CONTENT_FILTERING)
#include <WebCore/MockContentFilterSettings.h>
#endif

#if ENABLE(CONTENT_EXTENSIONS)
#include <WebCore/ResourceMonitorThrottlerHolder.h>
#endif

#if ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
#include <WebCore/DigitalCredentialsRequestData.h>
#include <WebCore/DigitalCredentialsResponseData.h>
#include <WebCore/ExceptionData.h>
#endif

#if HAVE(IMAGEIO_CODEC_COMPARISON_TELEMETRY_HANDLER)
#include <wtf/SoftLinking.h>
#include <wtf/darwin/XPCExtras.h>
#include <wtf/spi/darwin/XPCSPI.h>

SOFT_LINK_PRIVATE_FRAMEWORK_OPTIONAL(CoreAnalytics)
SOFT_LINK_OPTIONAL(CoreAnalytics, analytics_send_event_lazy, bool, __cdecl, (const char* eventName, xpc_object_t (^eventPayloadBuilder)(void)))
#endif

#define CONNECTION_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [webProcessIdentifier=%" PRIu64 "] NetworkConnectionToWebProcess::" fmt, this, this->webProcessIdentifier().toUInt64(), ##__VA_ARGS__)
#define CONNECTION_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [webProcessIdentifier=%" PRIu64 "] NetworkConnectionToWebProcess::" fmt, this, this->webProcessIdentifier().toUInt64(), ##__VA_ARGS__)

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, this->connection())
#define MESSAGE_CHECK_COMPLETION(assertion, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, this->connection(), completion)
#define MESSAGE_CHECK_WITH_RETURN_VALUE(assertion, returnValue) MESSAGE_CHECK_WITH_RETURN_VALUE_BASE(assertion, this->connection(), returnValue)

#define EXTRACT_WITH_MESSAGE_CHECK(name, untrusted, ...) \
    EXTRACT_WITH_MESSAGE_CHECK_BASE(this->connection(), name, untrusted, (void)0, __VA_ARGS__)

namespace WebKit {
using namespace WebCore;

Ref<NetworkConnectionToWebProcess> NetworkConnectionToWebProcess::create(WebCore::ProcessIdentifier webProcessIdentifier, PAL::SessionID sessionID, NetworkProcessConnectionParameters&& parameters, IPC::Connection::Identifier&& connectionIdentifier)
{
    return adoptRef(*new NetworkConnectionToWebProcess(webProcessIdentifier, sessionID, WTF::move(parameters), WTF::move(connectionIdentifier)));
}

NetworkConnectionToWebProcess::NetworkConnectionToWebProcess(WebCore::ProcessIdentifier webProcessIdentifier, PAL::SessionID sessionID, NetworkProcessConnectionParameters&& parameters, IPC::Connection::Identifier&& connectionIdentifier)
    : m_connection(IPC::Connection::createServerConnection(WTF::move(connectionIdentifier)))
    , m_sessionID(sessionID)
    , m_networkResourceLoaders([weakThis = WeakPtr { *this }](bool hasUpload) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->hasUploadStateChanged(hasUpload);
    })
#if ENABLE(WEB_RTC)
    , m_mdnsRegister(*this)
#endif
    , m_webProcessIdentifier(webProcessIdentifier)
    , m_schemeRegistry(NetworkSchemeRegistry::create())
    , m_originAccessPatterns(makeUniqueRef<NetworkOriginAccessPatterns>())
    , m_sharedPreferencesForWebProcess(parameters.sharedPreferencesForWebProcess)
    , m_hostedDomains(WTF::move(parameters.hostedDomains))
    , m_crossOriginIsolation(parameters.crossOriginIsolation)
#if PLATFORM(COCOA)
    , m_webProcessAuditToken(parameters.webProcessAuditToken.transform([](auto& token) { return token.auditToken(); }))
#endif
#if ENABLE(IPC_TESTING_API)
    , m_ipcTester(IPCTester::create())
#endif
{
    RELEASE_ASSERT(RunLoop::isMain());

#if ENABLE(SCRIPT_SOURCE_PROFILING)
    NetworkScriptSourceProfiler::sharedPreferencesDidChange(m_sharedPreferencesForWebProcess);
#endif

    RELEASE_LOG(Process, "%p - NetworkConnectionToWebProcess::NetworkConnectionToWebProcess: Create connection for web process core identifier %" PRIu64, this, webProcessIdentifier.toUInt64());

    // Use this flag to force synchronous messages to be treated as asynchronous messages in the WebProcess.
    // Otherwise, the WebProcess would process incoming synchronous IPC while waiting for a synchronous IPC
    // reply from the Network process, which would be unsafe.
    Ref protectedConnection = m_connection;
    protectedConnection->setOnlySendMessagesAsDispatchWhenWaitingForSyncReplyWhenProcessingSuchAMessage(true);
    protectedConnection->open(*this);
#if USE(RUNNINGBOARD)
    protectedConnection->setOutgoingMessageQueueIsGrowingLargeCallback([weakThis = WeakPtr { *this }] {
        ensureOnMainRunLoop([weakThis] {
            if (weakThis)
                protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::WakeUpWebProcessForIPC(weakThis->m_webProcessIdentifier), 0);
        });
    });
#endif

    establishSWServerConnection();

    RELEASE_LOG(Process, "%p - NetworkConnectionToWebProcess::NetworkConnectionToWebProcess: Connection for web process core identifier %" PRIu64 " established service worker server connection", this, webProcessIdentifier.toUInt64());

    establishSharedWorkerServerConnection();

    RELEASE_LOG(Process, "%p - NetworkConnectionToWebProcess::NetworkConnectionToWebProcess: Connection for web process core identifier %" PRIu64 " established shared worker connection", this, webProcessIdentifier.toUInt64());

#if !PLATFORM(WATCHOS)
    if (!m_sharedPreferencesForWebProcess.webSocketEnabled)
        CONNECTION_RELEASE_LOG(IPC, "NetworkConnectionToWebProcess: webSocketEnabled is false (version=%" PRIu64 ")", m_sharedPreferencesForWebProcess.version);
#endif
}

NetworkConnectionToWebProcess::~NetworkConnectionToWebProcess()
{
    RELEASE_ASSERT(RunLoop::isMain());

    m_connection->invalidate();

    // This may call hasUploadStateChanged().
    m_networkResourceLoaders.clear();

    for (auto identifier : m_deferredFetchQuotaReservations)
        NetworkProcess::singleton().releaseDeferredFetchQuota(identifier);

    closeAllEntangledMessagePorts();

    auto completionHandlers = std::exchange(m_messageBatchDeliveryCompletionHandlers, { });
    for (auto& completionHandler : borrow(completionHandlers).values())
        completionHandler();

#if HAVE(COOKIE_CHANGE_LISTENER_API)
    if (CheckedPtr networkStorageSession = storageSession())
        networkStorageSession->stopListeningForCookieChangeNotifications(*this, m_hostsWithCookieListeners);
#endif
    if (CheckedPtr networkStorageSession = storageSession())
        networkStorageSession->removeCookiesEnabledStateObserver(*this);

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics())
            resourceLoadStatistics->stopListeningForStorageAccessPermissionChanges(*this);
    }

#if USE(LIBWEBRTC)
    if (RefPtr rtcProvider = m_rtcProvider)
        rtcProvider->close();
#endif
#if ENABLE(WEB_RTC)
    unregisterToRTCDataChannelProxy();
#endif

    unregisterSWConnection();
    unregisterSharedWorkerConnection();
}

void NetworkConnectionToWebProcess::hasUploadStateChanged(bool hasUpload)
{
    CONNECTION_RELEASE_LOG(Loading, "hasUploadStateChanged: (hasUpload=%d)", hasUpload);
    protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::SetWebProcessHasUploads(m_webProcessIdentifier, hasUpload), 0);
}

void NetworkConnectionToWebProcess::loadImageForDecoding(WebCore::ResourceRequest&& request, WebPageProxyIdentifier pageID, uint64_t maximumBytesFromNetwork, CompletionHandler<void(std::expected<Ref<WebCore::FragmentedSharedBuffer>, WebCore::ResourceError>&&)>&& completionHandler)
{
    auto url = request.url();
    MESSAGE_CHECK_COMPLETION(url.isValid() && url.protocolIsInHTTPFamily(), completionHandler(makeUnexpected<WebCore::ResourceError>({ })));

    if (request.firstPartyForCookies().isValid())
        MESSAGE_CHECK_COMPLETION(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, request.firstPartyForCookies()), completionHandler(makeUnexpected<WebCore::ResourceError>({ })));
    else
        request.setAllowCookies(false);
    CheckedPtr networkSession = this->networkSession();
    if (!networkSession)
        return completionHandler(makeUnexpected<WebCore::ResourceError>({ }));
    networkSession->loadImageForDecoding(WTF::move(request), pageID, maximumBytesFromNetwork, WTF::move(completionHandler));
}

void NetworkConnectionToWebProcess::didCleanupResourceLoader(NetworkResourceLoader& loader)
{
    RELEASE_ASSERT(RunLoop::isMain());

    if (loader.isKeptAlive()) {
        NetworkProcess::singleton().removeKeptAliveLoad(loader);
        return;
    }

    m_networkResourceLoaders.remove(loader.coreIdentifier());
}

void NetworkConnectionToWebProcess::transferKeptAliveLoad(NetworkResourceLoader& loader)
{
    RELEASE_ASSERT(RunLoop::isMain());
    ASSERT(loader.isKeptAlive());
    ASSERT(m_networkResourceLoaders.get(loader.coreIdentifier()) == &loader);
    if (auto takenLoader = m_networkResourceLoaders.take(loader.coreIdentifier()))
        NetworkProcess::singleton().addKeptAliveLoad(takenLoader.releaseNonNull());
}

bool NetworkConnectionToWebProcess::dispatchMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    RELEASE_ASSERT(RunLoop::isMain());

    // For security reasons, Messages::NetworkProcess IPC is only supposed to come from the UIProcess.
    MESSAGE_CHECK_WITH_RETURN_VALUE(decoder.messageReceiverName() != Messages::NetworkProcess::messageReceiverName(), false);

    if (decoder.messageReceiverName() == Messages::NetworkBroadcastChannelRegistry::messageReceiverName()) {
        if (CheckedPtr networkSession = this->networkSession())
            networkSession->broadcastChannelRegistry().didReceiveMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::NetworkResourceLoader::messageReceiverName()) {
        MESSAGE_CHECK_WITH_RETURN_VALUE(AtomicObjectIdentifier<WebCore::ResourceLoaderIdentifierType>::isValidIdentifier(decoder.destinationID()), false);
        if (RefPtr loader = m_networkResourceLoaders.get(AtomicObjectIdentifier<WebCore::ResourceLoaderIdentifierType>(decoder.destinationID())))
            loader->didReceiveMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::NetworkSocketChannel::messageReceiverName()) {
        // FIXME: Replace this with message endpoint enablement check after root cause of rdar://problem/142320806 is fixed.
        if (!m_sharedPreferencesForWebProcess.webSocketEnabled) {
            CONNECTION_RELEASE_LOG_ERROR(IPC, "dispatchMessage: ignoring message '%s' as webSocketEnabled is false (version=%" PRIu64 ")", IPC::description(decoder.messageName()), m_sharedPreferencesForWebProcess.version);
            ASSERT_NOT_REACHED();
            return true;
        }

        MESSAGE_CHECK_WITH_RETURN_VALUE(AtomicObjectIdentifier<WebSocketIdentifierType>::isValidIdentifier(decoder.destinationID()), false);
        if (RefPtr channel = m_networkSocketChannels.get(AtomicObjectIdentifier<WebSocketIdentifierType>(decoder.destinationID())))
            channel->didReceiveMessage(connection, decoder);
        return true;
    }

#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (decoder.messageReceiverName() == Messages::NotificationManagerMessageHandler::messageReceiverName()) {
        MESSAGE_CHECK_WITH_RETURN_VALUE(builtInNotificationsEnabled(), false);
        if (CheckedPtr networkSession = this->networkSession())
            networkSession->notificationManager().didReceiveMessage(connection, decoder);
        return true;
    }
#endif
#if USE(LIBWEBRTC)
    if (decoder.messageReceiverName() == Messages::NetworkRTCMonitor::messageReceiverName()) {
        protect(rtcProvider())->didReceiveNetworkRTCMonitorMessage(connection, decoder);
        return true;
    }
#endif
#if ENABLE(WEB_RTC)
    if (decoder.messageReceiverName() == Messages::NetworkMDNSRegister::messageReceiverName()) {
        protect(mdnsRegister())->didReceiveMessage(connection, decoder);
        return true;
    }
#endif

    if (decoder.messageReceiverName() == Messages::NetworkTransportSession::messageReceiverName()) {
        MESSAGE_CHECK_WITH_RETURN_VALUE(WebTransportSessionIdentifier::isValidIdentifier(decoder.destinationID()), false);
        if (RefPtr networkTransportSession = m_networkTransportSessions.get(WebTransportSessionIdentifier(decoder.destinationID())))
            networkTransportSession->didReceiveMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::WebSWServerConnection::messageReceiverName()) {
        if (RefPtr swConnection = m_swConnection.get())
            swConnection->didReceiveMessage(connection, decoder);
        return true;
    }
    if (decoder.messageReceiverName() == Messages::WebSWServerToContextConnection::messageReceiverName()) {
        if (RefPtr swContextConnection = m_swContextConnection)
            swContextConnection->didReceiveMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::ServiceWorkerFetchTask::messageReceiverName()) {
        if (RefPtr swContextConnection = m_swContextConnection)
            swContextConnection->didReceiveFetchTaskMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::WebSharedWorkerServerConnection::messageReceiverName()) {
        if (RefPtr sharedWorkerConnection = m_sharedWorkerConnection.get())
            sharedWorkerConnection->didReceiveMessage(connection, decoder);
        return true;
    }
    if (decoder.messageReceiverName() == Messages::WebSharedWorkerServerToContextConnection::messageReceiverName()) {
        if (RefPtr sharedWorkerContextConnection = m_sharedWorkerContextConnection)
            sharedWorkerContextConnection->didReceiveMessage(connection, decoder);
        return true;
    }


#if ENABLE(APPLE_PAY_REMOTE_UI)
    if (decoder.messageReceiverName() == Messages::WebPaymentCoordinatorProxy::messageReceiverName()) {
        protect(paymentCoordinator())->didReceiveMessage(connection, decoder);
        return true;
    }
#endif

#if ENABLE(IPC_TESTING_API)
    if (decoder.messageReceiverName() == Messages::IPCTester::messageReceiverName()) {
        m_ipcTester->didReceiveMessage(connection, decoder);
        return true;
    }
#endif
    return false;
}

#if USE(LIBWEBRTC)
NetworkRTCProvider& NetworkConnectionToWebProcess::rtcProvider() LIFETIME_BOUND
{
    if (!m_rtcProvider)
        m_rtcProvider = NetworkRTCProvider::create(*this);
    return *m_rtcProvider;
}
#endif

void NetworkConnectionToWebProcess::createRTCProvider(CompletionHandler<void()>&& callback)
{
#if USE(LIBWEBRTC)
    rtcProvider();
#endif
    callback();
}

#if ENABLE(WEB_RTC)
void NetworkConnectionToWebProcess::connectToRTCDataChannelRemoteSource(WebCore::RTCDataChannelIdentifier localIdentifier, WebCore::RTCDataChannelIdentifier remoteIdentifier, CompletionHandler<void(std::optional<bool>)>&& callback)
{
    MESSAGE_CHECK_COMPLETION(localIdentifier.processIdentifier() == m_webProcessIdentifier, callback(false));
    RefPtr connectionToWebProcess = NetworkProcess::singleton().webProcessConnection(remoteIdentifier.processIdentifier());
    if (!connectionToWebProcess) {
        callback(false);
        return;
    }
    registerToRTCDataChannelProxy();
    connectionToWebProcess->registerToRTCDataChannelProxy();
    connectionToWebProcess->m_connection->sendWithAsyncReply(Messages::NetworkProcessConnection::ConnectToRTCDataChannelRemoteSource { remoteIdentifier, localIdentifier }, WTF::move(callback), 0);
}

void NetworkConnectionToWebProcess::registerToRTCDataChannelProxy()
{
    if (m_isRegisteredToRTCDataChannelProxy)
        return;
    m_isRegisteredToRTCDataChannelProxy = true;
    protect(NetworkProcess::singleton().rtcDataChannelProxy())->registerConnectionToWebProcess(*this);
}

void NetworkConnectionToWebProcess::unregisterToRTCDataChannelProxy()
{
    if (m_isRegisteredToRTCDataChannelProxy)
        protect(NetworkProcess::singleton().rtcDataChannelProxy())->unregisterConnectionToWebProcess(*this);
}
#endif

bool NetworkConnectionToWebProcess::dispatchSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& reply)
{
    // For security reasons, Messages::NetworkProcess IPC is only supposed to come from the UIProcess.
    MESSAGE_CHECK_WITH_RETURN_VALUE(decoder.messageReceiverName() != Messages::NetworkProcess::messageReceiverName(), false);

    if (decoder.messageReceiverName() == Messages::WebSWServerConnection::messageReceiverName()) {
        if (RefPtr swConnection = m_swConnection.get())
            swConnection->didReceiveSyncMessage(connection, decoder, reply);
        return true;
    }

#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (decoder.messageReceiverName() == Messages::NotificationManagerMessageHandler::messageReceiverName()) {
        MESSAGE_CHECK_WITH_RETURN_VALUE(builtInNotificationsEnabled(), false);
        if (CheckedPtr networkSession = this->networkSession())
            networkSession->notificationManager().didReceiveSyncMessage(connection, decoder, reply);
        return true;
    }
#endif

#if ENABLE(APPLE_PAY_REMOTE_UI)
    if (decoder.messageReceiverName() == Messages::WebPaymentCoordinatorProxy::messageReceiverName()) {
        protect(paymentCoordinator())->didReceiveSyncMessage(connection, decoder, reply);
        return true;
    }
#endif

#if ENABLE(IPC_TESTING_API)
    if (decoder.messageReceiverName() == Messages::IPCTester::messageReceiverName()) {
        m_ipcTester->didReceiveSyncMessage(connection, decoder, reply);
        return true;
    }
#endif

    return false;
}

void NetworkConnectionToWebProcess::closeAllEntangledMessagePorts()
{
    for (auto& port : std::exchange(m_processEntangledPorts, { }))
        protect(NetworkProcess::singleton().messagePortChannelRegistry())->didCloseMessagePort(port, MessagePortStatus::Unclaimed);
}

void NetworkConnectionToWebProcess::didClose(IPC::Connection& connection)
{
    m_isClosed = true;

    closeAllEntangledMessagePorts();

    // Stop the ServiceWorker context connection before unregistering clients so unloading clients
    // do not target the closing connection, then recreate it only if other processes still need it.
    RefPtr swContextConnection = std::exchange(m_swContextConnection, nullptr);
    bool removedSWContextConnection = swContextConnection && swContextConnection->stop(WebCore::SWServer::ShouldCreateReplacementConnection::No);
    unregisterSWConnection();
    if (removedSWContextConnection) {
        if (RefPtr server = swContextConnection->server(); server && server->needsContextConnectionForRegistrableDomain(swContextConnection->registrableDomain()))
            server->createContextConnection(swContextConnection->site(), swContextConnection->serviceWorkerPageIdentifier(), swContextConnection->crossOriginEmbedderPolicyValue());
    }

    // Unregister SharedWorker clients before tearing down m_sharedWorkerContextConnection so
    // removeContextConnection does not spawn a replacement process for this closing process.
    unregisterSharedWorkerConnection();
    m_sharedWorkerContextConnection = nullptr;

    // Deferred fetches have to go out before the loaders below are aborted.
    sendAllDeferredFetches();

#if OS(DARWIN)
    CONNECTION_RELEASE_LOG(Loading, "didClose: WebProcess (%d) closed its connection. Aborting related loaders.", connection.remoteProcessID());
#else
    CONNECTION_RELEASE_LOG(Loading, "didClose: WebProcess closed its connection. Aborting related loaders.");
#endif

    while (!m_networkResourceLoaders.isEmpty())
        Ref { m_networkResourceLoaders.begin()->value }->abort();

    if (CheckedPtr networkSession = this->networkSession()) {
        networkSession->broadcastChannelRegistry().removeConnection(connection);
        for (auto& [url, topOrigin] : m_blobURLs)
            networkSession->blobRegistry().unregisterBlobURL(url, topOrigin);
        for (auto& [urlAndOrigin, count] : m_blobURLHandles) {
            auto& [url, topOrigin] = urlAndOrigin;
            for (unsigned i = 0; i < count; ++i)
                networkSession->blobRegistry().unregisterBlobURLHandle(url, topOrigin);
        }
    }

    // All trackers of resources that were in the middle of being loaded were
    // stopped with the abort() calls above, but we still need to sweep up the
    // root activity trackers.
    stopAllNetworkActivityTracking();

    Ref networkProcess = NetworkProcess::singleton();
    networkProcess->connectionToWebProcessClosed(connection, m_sessionID);
    networkProcess->removeNetworkConnectionToWebProcess(*this);

#if USE(LIBWEBRTC)
    if (RefPtr rtcProvider = m_rtcProvider) {
        rtcProvider->close();
        m_rtcProvider = nullptr;
    }
#endif

#if ENABLE(APPLE_PAY_REMOTE_UI)
    m_paymentCoordinator = nullptr;
#endif
}

void NetworkConnectionToWebProcess::didReceiveInvalidMessage(IPC::Connection&, IPC::MessageName messageName, const Vector<uint32_t>&)
{
    RELEASE_LOG_FAULT_WITH_PAYLOAD(IPC, "Received an invalid message %s (%u) from WebContent process %" PRIu64 ", requesting for it to be terminated.", description(messageName), static_cast<unsigned>(messageName), m_webProcessIdentifier.toUInt64());
    protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::TerminateWebProcess(m_webProcessIdentifier, messageName), 0);
}

void NetworkConnectionToWebProcess::queryLocalNetworkAccessPermission(std::optional<WebPageProxyIdentifier> webPageProxyID, IPC::Untrusted<WebCore::ClientOrigin>&& untrustedOrigin, WebCore::IPAddressSpace addressSpace, CompletionHandler<void(std::optional<WebCore::PermissionState>)>&& completion)
{
    auto origin = WTF::move(untrustedOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    protect(NetworkProcess::singleton().parentProcessConnection())->sendWithAsyncReply(Messages::NetworkProcessProxy::QueryLocalNetworkAccessPermission(sessionID(), webPageProxyID, origin, addressSpace), WTF::move(completion));
}

void NetworkConnectionToWebProcess::createSocketChannel(const ResourceRequest& request, const String& protocol, WebSocketIdentifier identifier, WebPageProxyIdentifier webPageProxyID, std::optional<FrameIdentifier> frameID, std::optional<PageIdentifier> pageID, IPC::Untrusted<WebCore::ClientOrigin>&& untrustedClientOrigin, bool hadMainFrameMainResourcePrivateRelayed, bool allowPrivacyProxy, OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections, WebCore::StoredCredentialsPolicy storedCredentialsPolicy, WebCore::IsInitiatedByWorker isInitiatedByWorker)
{
    auto clientOrigin = WTF::move(untrustedClientOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    MESSAGE_CHECK(request.url().isValid());
    MESSAGE_CHECK(request.url().protocolIs("ws"_s) || request.url().protocolIs("wss"_s));
    MESSAGE_CHECK(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, request.firstPartyForCookies()));
    if (!NetworkProcess::singleton().allowsWebPageProxyIdentifier(m_webProcessIdentifier, webPageProxyID)) {
        RELEASE_LOG_ERROR(IPC, "createSocketChannel: dropping request from process %" PRIu64 " for pageID not in allow-list", m_webProcessIdentifier.toUInt64());
        return;
    }
    if (RegistrableDomain(request.firstPartyForCookies()).isEmpty()) {
        CONNECTION_RELEASE_LOG(Loading, "createSocketChannel: forcing EphemeralStateless because Web process is not allowed to use firstPartyForCookies %" SENSITIVE_LOG_STRING " for url %" SENSITIVE_LOG_STRING, request.firstPartyForCookies(), request.url());
        storedCredentialsPolicy = WebCore::StoredCredentialsPolicy::EphemeralStateless;
    }

    ASSERT(!m_networkSocketChannels.contains(identifier));
    if (RefPtr channel = NetworkSocketChannel::create(*this, m_sessionID, request, protocol, identifier, webPageProxyID, frameID, pageID, clientOrigin, hadMainFrameMainResourcePrivateRelayed, allowPrivacyProxy, advancedPrivacyProtections, storedCredentialsPolicy, isInitiatedByWorker))
        m_networkSocketChannels.add(identifier, channel.releaseNonNull());
}

void NetworkConnectionToWebProcess::removeSocketChannel(WebSocketIdentifier identifier)
{
    ASSERT(m_networkSocketChannels.contains(identifier));
    m_networkSocketChannels.remove(identifier);
}

void NetworkConnectionToWebProcess::countWebSocketChannelsForTesting(CompletionHandler<void(uint32_t)>&& completionHandler)
{
    completionHandler(static_cast<uint32_t>(m_networkSocketChannels.size()));
}

CredentiallessSupport NetworkConnectionToWebProcess::credentiallessSupport() const
{
    return WebCore::credentiallessSupport(m_sharedPreferencesForWebProcess.crossOriginEmbedderPolicyCredentiallessEnabled);
}

NetworkSession* NetworkConnectionToWebProcess::networkSession()
{
    return NetworkProcess::singleton().networkSession(m_sessionID);
}

Vector<Ref<WebCore::BlobDataFileReference>> NetworkConnectionToWebProcess::resolveBlobReferences(NetworkResourceLoadParameters& loadParameters)
{
    CONNECTION_RELEASE_LOG(Loading, "resolveBlobReferences: (parentPID=%d, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ")", loadParameters.parentPID, loadParameters.webPageProxyID.toUInt64(), loadParameters.webPageID.toUInt64(), loadParameters.webFrameID.toUInt64(), loadParameters.identifier ? loadParameters.identifier->toUInt64() : 0);

    CheckedPtr session = networkSession();
    if (!session)
        return { };

    auto& blobRegistry = session->blobRegistry();

    Vector<Ref<WebCore::BlobDataFileReference>> files;
    if (RefPtr body = loadParameters.request.httpBody()) {
        for (auto& element : body->elements()) {
            if (auto* blobData = std::get_if<FormDataElement::EncodedBlobData>(&element.data))
                files.appendVector(blobRegistry.filesInBlob(blobData->url));
        }
        loadParameters.request.setHTTPBody(body->resolveBlobReferences(&blobRegistry));
    }

    return files;
}

RefPtr<ServiceWorkerFetchTask> NetworkConnectionToWebProcess::createFetchTask(NetworkResourceLoader& loader, const ResourceRequest& request)
{
    RefPtr swConnection = this->swConnection();
    return swConnection ? swConnection->createFetchTask(loader, request) : nullptr;
}

void NetworkConnectionToWebProcess::scheduleResourceLoad(NetworkResourceLoadParameters&& loadParameters, std::optional<NetworkResourceLoadIdentifier> existingLoaderToResume)
{
    bool allowCookieAccess = NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, loadParameters.request.firstPartyForCookies());
    if (!allowCookieAccess) [[unlikely]]
        RELEASE_LOG_ERROR(Loading, "scheduleResourceLoad: Web process does not have cookie access to url %" SENSITIVE_LOG_STRING " for request %" SENSITIVE_LOG_STRING, loadParameters.request.firstPartyForCookies(), loadParameters.request.url());

    MESSAGE_CHECK(allowCookieAccess);
    if (!NetworkProcess::singleton().allowsWebPageProxyIdentifier(m_webProcessIdentifier, loadParameters.webPageProxyID)) {
        RELEASE_LOG_ERROR(Loading, "scheduleResourceLoad: dropping load from process %" PRIu64 " for pageID not in allow-list", m_webProcessIdentifier.toUInt64());
        return;
    }

    CONNECTION_RELEASE_LOG(Loading, "scheduleResourceLoad: (parentPID=%d, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ", existingLoaderToResume=%" PRIu64 ")", loadParameters.parentPID, loadParameters.webPageProxyID.toUInt64(), loadParameters.webPageID.toUInt64(), loadParameters.webFrameID.toUInt64(), loadParameters.identifier ? loadParameters.identifier->toUInt64() : 0, existingLoaderToResume ? existingLoaderToResume->toUInt64() : 0);

    auto identifier = loadParameters.identifier;
    MESSAGE_CHECK(identifier);

    if (CheckedPtr session = networkSession()) {
        Ref server = session->ensureSWServer();
        auto topOrigin = loadParameters.topOriginForServiceWorkers(loadParameters.request);
        if (!server->isImportCompletedForOrigin(topOrigin)) {
            CONNECTION_RELEASE_LOG(Loading, "scheduleResourceLoad: Deferring resource load until service worker registrations for origin are imported");
            m_loadsWaitingForServiceWorkerImport.add(*identifier);
            server->importRegistrationsForOrigin(topOrigin, [this, protectedThis = Ref { *this }, identifier = *identifier, loadParameters = WTF::move(loadParameters), existingLoaderToResume] mutable {
                if (!m_loadsWaitingForServiceWorkerImport.remove(identifier)) {
                    CONNECTION_RELEASE_LOG(Loading, "scheduleResourceLoad: Dropping deferred resource load %" PRIu64 " that was removed while service worker registrations were being imported", identifier.toUInt64());
                    return;
                }

                if (!NetworkProcess::singleton().webProcessConnection(webProcessIdentifier()))
                    return;

                scheduleResourceLoad(WTF::move(loadParameters), existingLoaderToResume);
            });
            return;
        }
    }

    RELEASE_ASSERT(RunLoop::isMain());
    ASSERT(!m_networkResourceLoaders.contains(*identifier));

    if (existingLoaderToResume) {
        if (CheckedPtr session = networkSession()) {
            auto claim = session->takeLoaderAwaitingWebProcessTransfer(*existingLoaderToResume, m_webProcessIdentifier);
            switch (claim.outcome) {
            case NetworkSession::LoaderAwaitingWebProcessTransferOutcome::Success:
                CONNECTION_RELEASE_LOG(Loading, "scheduleResourceLoad: Resuming existing NetworkResourceLoader");
                completeQueuedExistingLoaderResume(claim.loader.releaseNonNull(), WTF::move(loadParameters));
                return;
            case NetworkSession::LoaderAwaitingWebProcessTransferOutcome::WrongCaller:
                MESSAGE_CHECK(false);
                return;
            case NetworkSession::LoaderAwaitingWebProcessTransferOutcome::Pending:
                if (!session->queuePendingLoaderClaim(*existingLoaderToResume, *this, WTF::move(loadParameters))) {
                    CONNECTION_RELEASE_LOG_ERROR(Loading, "scheduleResourceLoad: Pending-claim queue full for parked loader %" PRIu64, existingLoaderToResume->toUInt64());
                    MESSAGE_CHECK(false);
                }
                return;
            case NetworkSession::LoaderAwaitingWebProcessTransferOutcome::NotFound:
                CONNECTION_RELEASE_LOG_ERROR(Loading, "scheduleResourceLoad: Could not find existing NetworkResourceLoader to resume, will do a fresh load");
                break;
            }
        } else
            CONNECTION_RELEASE_LOG_ERROR(Loading, "scheduleResourceLoad: Could not find network session of existing NetworkResourceLoader to resume, will do a fresh load");
    }

    if (loadParameters.shouldRecordFrameLoadForStorageAccess && loadParameters.mainResourceNavigationDataForAnyFrame) {
        if (CheckedPtr session = networkSession()) {
            if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
                resourceLoadStatistics->recordFrameLoadForStorageAccess(loadParameters.webPageProxyID, loadParameters.webFrameID, RegistrableDomain { loadParameters.request.url() });
        }
    }

    Ref loader = m_networkResourceLoaders.add(*identifier, NetworkResourceLoader::create(WTF::move(loadParameters), *this)).iterator->value;

    loader->startWithServiceWorker();
}

void NetworkConnectionToWebProcess::completeQueuedExistingLoaderResume(Ref<NetworkResourceLoader>&& loaderMoveIn, NetworkResourceLoadParameters&& loadParameters)
{
    const Ref loader = WTF::move(loaderMoveIn);
    auto identifier = loadParameters.identifier;
    ASSERT(identifier);
    m_networkResourceLoaders.add(*identifier, loader.copyRef());
    loader->transferToNewWebProcess(*this, loadParameters);
}

#if ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
void NetworkConnectionToWebProcess::presentDigitalCredentialRequest(WebPageProxyIdentifier webPageProxyID, WebCore::DigitalCredentialsRequestData&& requestData, Vector<WebCore::UnvalidatedDigitalCredentialRequest>&& rawRequests, CompletionHandler<void(std::expected<WebCore::DigitalCredentialsResponseData, WebCore::ExceptionData>&&)>&& completionHandler)
{
    auto notAllowed = [&] {
        completionHandler(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::NotAllowedError, "Digital credentials request is not allowed."_s }));
    };
    MESSAGE_CHECK_COMPLETION(m_sharedPreferencesForWebProcess.digitalCredentialsEnabled, notAllowed());
    MESSAGE_CHECK_COMPLETION(rawRequests.size() == requestData.requests.size(), notAllowed());
    MESSAGE_CHECK_COMPLETION(NetworkProcess::singleton().allowsWebPageProxyIdentifier(m_webProcessIdentifier, webPageProxyID), notAllowed());
    MESSAGE_CHECK_COMPLETION(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, WebCore::RegistrableDomain { requestData.topOrigin }), notAllowed());

    CONNECTION_RELEASE_LOG(Loading, "presentDigitalCredentialRequest: %zu requests", requestData.requests.size());

    // FIXME: Present the request once there is platform support.
    completionHandler(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::NotSupportedError, "Digital credentials are not available in this app."_s }));
}
#endif

void NetworkConnectionToWebProcess::terminateForInvalidLoaderResumeClaim()
{
    RELEASE_LOG_FAULT(IPC, "NetworkConnectionToWebProcess::terminateForInvalidLoaderResumeClaim: WebContent process %" PRIu64 " queued a resume for a parked NetworkResourceLoader assigned to a different process; requesting termination", m_webProcessIdentifier.toUInt64());
    protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::TerminateWebProcess(m_webProcessIdentifier, IPC::MessageName::NetworkConnectionToWebProcess_ScheduleResourceLoad), 0);
}

void NetworkConnectionToWebProcess::performSynchronousLoad(NetworkResourceLoadParameters&& loadParameters, CompletionHandler<void(const ResourceError&, const ResourceResponse, Vector<uint8_t>&&)>&& reply)
{
    MESSAGE_CHECK(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, loadParameters.request.firstPartyForCookies()));
    if (!NetworkProcess::singleton().allowsWebPageProxyIdentifier(m_webProcessIdentifier, loadParameters.webPageProxyID)) {
        RELEASE_LOG_ERROR(Loading, "performSynchronousLoad: dropping load from process %" PRIu64 " for pageID not in allow-list", m_webProcessIdentifier.toUInt64());
        return reply({ }, { }, { });
    }
    CONNECTION_RELEASE_LOG(Loading, "performSynchronousLoad: (parentPID=%d, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ")", loadParameters.parentPID, loadParameters.webPageProxyID.toUInt64(), loadParameters.webPageID.toUInt64(), loadParameters.webFrameID.toUInt64(), loadParameters.identifier ? loadParameters.identifier->toUInt64() : 0);

    auto identifier = loadParameters.identifier;
    RELEASE_ASSERT(identifier);
    RELEASE_ASSERT(RunLoop::isMain());
    ASSERT(!m_networkResourceLoaders.contains(*identifier));

    auto loader = NetworkResourceLoader::create(WTF::move(loadParameters), *this, WTF::move(reply));
    m_networkResourceLoaders.add(*identifier, loader.copyRef());
    loader->start();
}

void NetworkConnectionToWebProcess::testProcessIncomingSyncMessagesWhenWaitingForSyncReply(WebPageProxyIdentifier pageID, CompletionHandler<void(bool)>&& reply)
{
    auto syncResult = protect(NetworkProcess::singleton().parentProcessConnection())->sendSync(Messages::NetworkProcessProxy::TestProcessIncomingSyncMessagesWhenWaitingForSyncReply(pageID), 0);
    auto [handled] = syncResult.takeReplyOr(false);
    reply(handled);
}

void NetworkConnectionToWebProcess::reserveDeferredFetchQuota(WebPageProxyIdentifier pageIdentifier, FrameIdentifier controlFrameIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&& untrustedReportingOrigin, uint64_t maximumQuota, bool isTopLevelControlFrame, uint64_t requestedBytes, CompletionHandler<void(std::optional<WebCore::DeferredFetchIdentifier>, uint64_t)>&& completionHandler)
{
    auto reportingOrigin = WTF::move(untrustedReportingOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    // The web process supplies the page and the control frame, so check the page is one this
    // connection is allowed to act for. The frame identifier itself cannot be validated here,
    // but it no longer grants anything: every reservation is drawn from that page's pools, so
    // inventing frame identifiers divides the page's quota rather than multiplying it.
    MESSAGE_CHECK_COMPLETION(NetworkProcess::singleton().allowsWebPageProxyIdentifier(m_webProcessIdentifier, pageIdentifier), completionHandler(std::nullopt, 0));

    auto [reservationIdentifier, availableBytes] = NetworkProcess::singleton().reserveDeferredFetchQuota(pageIdentifier, controlFrameIdentifier, reportingOrigin, maximumQuota, isTopLevelControlFrame, requestedBytes);
    if (reservationIdentifier)
        m_deferredFetchQuotaReservations.add(*reservationIdentifier);
    completionHandler(reservationIdentifier, availableBytes);
}

void NetworkConnectionToWebProcess::addDeferredFetch(WebCore::DeferredFetchIdentifier reservationIdentifier, NetworkResourceLoadParameters&& parameters)
{
    MESSAGE_CHECK(m_deferredFetchQuotaReservations.contains(reservationIdentifier));
    MESSAGE_CHECK(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, parameters.request.firstPartyForCookies()));

    // A blob body outlives the document that queued it, and the document revokes its blob
    // URLs on teardown, so hold a handle until the fetch is sent or discarded.
    retainBlobURLsForDeferredFetch(reservationIdentifier, parameters);

    m_deferredFetches.set(reservationIdentifier, makeUniqueWithoutFastMallocCheck<NetworkResourceLoadParameters>(WTF::move(parameters)));
}

void NetworkConnectionToWebProcess::retainBlobURLsForDeferredFetch(WebCore::DeferredFetchIdentifier reservationIdentifier, const NetworkResourceLoadParameters& parameters)
{
    CheckedPtr session = networkSession();
    if (!session)
        return;

    RefPtr body = parameters.request.httpBody();
    if (!body)
        return;

    auto topOrigin = parameters.topOrigin ? std::optional { parameters.topOrigin->data() } : std::nullopt;
    Vector<URL> blobURLs;
    for (auto& element : body->elements()) {
        if (auto* blobData = std::get_if<FormDataElement::EncodedBlobData>(&element.data)) {
            session->blobRegistry().registerBlobURLHandle(blobData->url, topOrigin);
            blobURLs.append(blobData->url);
        }
    }
    if (!blobURLs.isEmpty())
        m_deferredFetchBlobURLs.add(reservationIdentifier, WTF::move(blobURLs));
}

void NetworkConnectionToWebProcess::releaseBlobURLsForDeferredFetch(WebCore::DeferredFetchIdentifier reservationIdentifier, const NetworkResourceLoadParameters* parameters)
{
    auto blobURLs = m_deferredFetchBlobURLs.take(reservationIdentifier);
    if (blobURLs.isEmpty())
        return;

    CheckedPtr session = networkSession();
    if (!session)
        return;

    auto topOrigin = parameters && parameters->topOrigin ? std::optional { parameters->topOrigin->data() } : std::nullopt;
    for (size_t index = 0; index < blobURLs.size(); ++index) {
        auto url = blobURLs[index];
        session->blobRegistry().unregisterBlobURLHandle(url, topOrigin);
    }
}

void NetworkConnectionToWebProcess::sendDeferredFetch(WebCore::DeferredFetchIdentifier reservationIdentifier)
{
    auto parameters = m_deferredFetches.take(reservationIdentifier);
    if (!parameters)
        return;

    CONNECTION_RELEASE_LOG(Loading, "sendDeferredFetch: (reservationIdentifier=%" PRIu64 ")", reservationIdentifier.toUInt64());

    // The load is marked keepalive, so if this connection goes away while it is in flight the
    // network session takes it over. The blob handles can go once the load owns the body.
    scheduleResourceLoad(NetworkResourceLoadParameters { *parameters }, std::nullopt);
    releaseBlobURLsForDeferredFetch(reservationIdentifier, parameters.get());
    releaseDeferredFetchQuota(reservationIdentifier);
}

void NetworkConnectionToWebProcess::removeDeferredFetch(WebCore::DeferredFetchIdentifier reservationIdentifier)
{
    auto parameters = m_deferredFetches.take(reservationIdentifier);
    releaseBlobURLsForDeferredFetch(reservationIdentifier, parameters.get());
    releaseDeferredFetchQuota(reservationIdentifier);
}

void NetworkConnectionToWebProcess::sendAllDeferredFetches()
{
    // A document that goes away without deactivating, including when its process disappears,
    // still has to have its deferred fetches sent.
    auto deferredFetches = std::exchange(m_deferredFetches, { });
    for (auto& [reservationIdentifier, parameters] : borrow(deferredFetches)) {
        CONNECTION_RELEASE_LOG(Loading, "sendAllDeferredFetches: (reservationIdentifier=%" PRIu64 ")", reservationIdentifier.toUInt64());
        scheduleResourceLoad(NetworkResourceLoadParameters { *parameters }, std::nullopt);
        releaseBlobURLsForDeferredFetch(reservationIdentifier, parameters.get());
    }
}

void NetworkConnectionToWebProcess::releaseDeferredFetchQuota(WebCore::DeferredFetchIdentifier identifier)
{
    if (!m_deferredFetchQuotaReservations.remove(identifier))
        return;
    NetworkProcess::singleton().releaseDeferredFetchQuota(identifier);
}

void NetworkConnectionToWebProcess::setOnLineState(bool isOnLine)
{
    m_connection->send(Messages::NetworkProcessConnection::SetOnLineState(isOnLine), 0);
}

void NetworkConnectionToWebProcess::cookieAcceptPolicyChanged(HTTPCookieAcceptPolicy newPolicy)
{
    m_connection->send(Messages::NetworkProcessConnection::CookieAcceptPolicyChanged(newPolicy), 0);
}

void NetworkConnectionToWebProcess::removeLoadIdentifier(WebCore::ResourceLoaderIdentifier identifier)
{
    RELEASE_ASSERT(RunLoop::isMain());

    if (m_loadsWaitingForServiceWorkerImport.remove(identifier)) {
        CONNECTION_RELEASE_LOG(Loading, "removeLoadIdentifier: Removing identifier %" PRIu64 " of a resource load waiting for service worker registrations to be imported", identifier.toUInt64());
        return;
    }

    RefPtr<NetworkResourceLoader> loader = m_networkResourceLoaders.get(identifier);

    // It's possible we have no loader for this identifier if the NetworkProcess crashed and this was a respawned NetworkProcess.
    if (!loader)
        return;

    // Abort the load now, as the WebProcess won't be able to respond to messages any more which might lead
    // to leaked loader resources (connections, threads, etc).
    CONNECTION_RELEASE_LOG(Loading, "removeLoadIdentifier: Removing identifier %" PRIu64 " and aborting corresponding loader", identifier.toUInt64());
    loader->abort();
    ASSERT(!m_networkResourceLoaders.contains(identifier));
}

void NetworkConnectionToWebProcess::pageLoadCompleted(PageIdentifier webPageID)
{
    stopAllNetworkActivityTrackingForPage(webPageID, NetworkActivityTracker::CompletionCode::Success);
}

void NetworkConnectionToWebProcess::browsingContextRemoved(WebPageProxyIdentifier webPageProxyID, PageIdentifier webPageID, FrameIdentifier webFrameID)
{
    if (CheckedPtr session = NetworkProcess::singleton().networkSession(sessionID())) {
        if (RefPtr cache = session->cache())
            cache->browsingContextRemoved(webPageProxyID, webPageID, webFrameID);
    }
    m_lastRootActivityCompletionCodesForTesting.remove(webPageID);
}

void NetworkConnectionToWebProcess::recordLocalNetworkAccessFrame(FrameIdentifier frameID, LocalNetworkAccessFrameRecord&& record)
{
    m_localNetworkAccessFrameRecords.set(frameID, WTF::move(record));
}

void NetworkConnectionToWebProcess::addPendingClientSettings(WTF::UUID resultingClientIdentifier, NetworkClientSettings&& settings)
{
    m_pendingClientSettings.set({ resultingClientIdentifier, m_webProcessIdentifier }, makeUniqueRef<NetworkClientSettings>(WTF::move(settings)));
}

void NetworkConnectionToWebProcess::removePendingClientSettings(WTF::UUID resultingClientIdentifier)
{
    m_pendingClientSettings.remove({ resultingClientIdentifier, m_webProcessIdentifier });
}

void NetworkConnectionToWebProcess::documentCommitted(WTF::UUID resultingClientIdentifier, WTF::UUID documentIdentifier)
{
    auto settings = m_pendingClientSettings.take({ resultingClientIdentifier, m_webProcessIdentifier });
    if (!settings)
        return;
    m_clientSettings.add({ documentIdentifier, m_webProcessIdentifier }, makeUniqueRefFromNonNullUniquePtr(WTF::move(settings)));
}

void NetworkConnectionToWebProcess::documentDestroyed(WTF::UUID identifier)
{
    ScriptExecutionContextIdentifier key { identifier, m_webProcessIdentifier };
    m_pendingClientSettings.remove(key);
    m_clientSettings.remove(key);
}

void NetworkConnectionToWebProcess::clientSettingsForTesting(WTF::UUID documentIdentifier, CompletionHandler<void(std::optional<SecurityOriginData>&&, PolicyContainer&&)>&& completionHandler)
{
    auto iterator = m_clientSettings.find({ documentIdentifier, m_webProcessIdentifier });
    if (iterator == m_clientSettings.end())
        return completionHandler(std::nullopt, { });
    completionHandler(SecurityOriginData { iterator->value->origin }, PolicyContainer { iterator->value->policyContainer });
}

auto NetworkConnectionToWebProcess::localNetworkAccessFrameRecord(FrameIdentifier frameID, std::optional<FrameIdentifier> parentFrameID) const -> std::optional<LocalNetworkAccessFrameRecord>
{
    if (auto record = m_localNetworkAccessFrameRecords.getOptional(frameID))
        return record;
    if (!parentFrameID)
        return std::nullopt;
    return m_localNetworkAccessFrameRecords.getOptional(*parentFrameID);
}

void NetworkConnectionToWebProcess::prefetchDNS(const String& hostname)
{
    if (CheckedPtr networkSession = this->networkSession(); networkSession && networkSession->canPrefetchDNS())
        WebCore::prefetchDNS(hostname);
}

void NetworkConnectionToWebProcess::sendH2Ping(URL&& url, WebPageProxyIdentifier webPageProxyID, WebCore::PageIdentifier webPageID, WebCore::FrameIdentifier webFrameID, std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain, OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtections, CompletionHandler<void(std::expected<Seconds, ResourceError>&&)>&& completionHandler)
{
#if ENABLE(SERVER_PRECONNECT)
    CheckedPtr networkSession = this->networkSession();
    if (!networkSession)
        return completionHandler(makeUnexpected(internalError(url)));

    NetworkLoadParameters parameters;
    parameters.webPageProxyID = webPageProxyID;
    parameters.webPageID = webPageID;
    parameters.webFrameID = webFrameID;
    parameters.parentPID = legacyPresentingApplicationPID();
    parameters.shouldPreconnectOnly = PreconnectOnly::Yes;
    parameters.isNavigatingToAppBoundDomain = isNavigatingToAppBoundDomain;
    parameters.advancedPrivacyProtections = advancedPrivacyProtections;
    parameters.request = ResourceRequest { WTF::move(url) };

    auto pingURL = parameters.request.url();
    Ref task = PreconnectTask::create(*networkSession, WTF::move(parameters));
    task->setH2PingCallback(pingURL, WTF::move(completionHandler));
    task->start();
#else
    ASSERT_NOT_REACHED();
    completionHandler(makeUnexpected(internalError(url)));
#endif // ENABLE(SERVER_PRECONNECT)
}

void NetworkConnectionToWebProcess::preconnectTo(PreconnectRequest&& preconnectRequest)
{
    MESSAGE_CHECK(!preconnectRequest.request.httpBody());

    CONNECTION_RELEASE_LOG(Loading, "preconnectTo: (parentPID=%d, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ")", legacyPresentingApplicationPID(), preconnectRequest.webPageProxyID.toUInt64(), preconnectRequest.webPageID.toUInt64(), preconnectRequest.webFrameID.toUInt64(), preconnectRequest.preconnectionIdentifier ? preconnectRequest.preconnectionIdentifier->toUInt64() : 0);

    auto completionHandler = [this, protectedThis = Ref { *this }, preconnectionIdentifier = preconnectRequest.preconnectionIdentifier](const ResourceError& error) {
        if (preconnectionIdentifier)
            didFinishPreconnection(*preconnectionIdentifier, error);
    };

#if ENABLE(LEGACY_CUSTOM_PROTOCOL_MANAGER)
    if (RefPtr { NetworkProcess::singleton().supplement<LegacyCustomProtocolManager>() }->supportsScheme(preconnectRequest.request.url().protocol().toString())) {
        completionHandler(internalError(preconnectRequest.request.url()));
        return;
    }
#endif

#if ENABLE(SERVER_PRECONNECT)
    CheckedPtr session = networkSession();
    if (session && session->allowsServerPreconnect()) {
        NetworkLoadParameters parameters;
        parameters.webPageProxyID = preconnectRequest.webPageProxyID;
        parameters.webPageID = preconnectRequest.webPageID;
        parameters.webFrameID = preconnectRequest.webFrameID;
        parameters.parentPID = legacyPresentingApplicationPID();
        parameters.storedCredentialsPolicy = preconnectRequest.storedCredentialsPolicy;
        parameters.shouldPreconnectOnly = PreconnectOnly::Yes;
        parameters.isNavigatingToAppBoundDomain = preconnectRequest.isNavigatingToAppBoundDomain;
        parameters.advancedPrivacyProtections = preconnectRequest.advancedPrivacyProtections;
        parameters.request = WTF::move(preconnectRequest.request);

        Ref preconnectTask = PreconnectTask::create(*session, WTF::move(parameters));
        preconnectTask->start([completionHandler = WTF::move(completionHandler)] (const ResourceError& error, const WebCore::NetworkLoadMetrics&) {
            completionHandler(error);
        });
        return;
    }
#endif
    completionHandler(internalError(preconnectRequest.request.url()));
}

void NetworkConnectionToWebProcess::isResourceLoadFinished(WebCore::ResourceLoaderIdentifier loadIdentifier, CompletionHandler<void(bool)>&& callback)
{
    callback(!m_networkResourceLoaders.contains(loadIdentifier));
}

void NetworkConnectionToWebProcess::didFinishPreconnection(WebCore::ResourceLoaderIdentifier preconnectionIdentifier, const ResourceError& error)
{
    if (!m_connection->isValid())
        return;

    m_connection->send(Messages::NetworkProcessConnection::DidFinishPreconnection(preconnectionIdentifier, error), 0);
}

NetworkStorageSession* NetworkConnectionToWebProcess::storageSession()
{
    return NetworkProcess::singleton().storageSession(m_sessionID);
}

bool NetworkConnectionToWebProcess::consumeDownloadAuthorization(DownloadID downloadID)
{
    auto authorizedProcess = NetworkProcess::singleton().authorizedProcessForDownload(downloadID);

    if (!authorizedProcess) {
        CONNECTION_RELEASE_LOG_ERROR(Loading, "consumeDownloadAuthorization: refusing to start download %" PRIu64 " because it is not authorized", downloadID.toUInt64());
        return false;
    }

    // FIXME: add runtime feature flag in follow-up.
    MESSAGE_CHECK_WITH_RETURN_VALUE(*authorizedProcess == m_webProcessIdentifier, false);

    NetworkProcess::singleton().removeAuthorizedDownload(downloadID);
    return true;
}

void NetworkConnectionToWebProcess::startDownload(DownloadID downloadID, const ResourceRequest& request, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedTopOrigin, std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain, OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtections, const String& suggestedName, FromDownloadAttribute fromDownloadAttribute, std::optional<WebCore::FrameIdentifier> frameID, std::optional<WebCore::PageIdentifier> pageID)
{
    std::optional<WebCore::SecurityOriginData> topOrigin;
    if (SecurityFlags::radar194000394()) {
        EXTRACT_WITH_MESSAGE_CHECK(checkedTopOrigin, untrustedTopOrigin, ProcessMayClaimFirstPartyForCookies { NetworkProcess::singleton(), m_webProcessIdentifier, ShouldCheckWithoutSiteIsolation::No });
        // DownloadManager looks up a blob URL in the partition topOrigin names, and without one it skips the partition check.
        MESSAGE_CHECK(checkedTopOrigin || !request.url().protocolIsBlob());
        topOrigin = WTF::move(checkedTopOrigin);
    } else
        topOrigin = WTF::move(untrustedTopOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::DisabledBySecurityFlag);

    if (!consumeDownloadAuthorization(downloadID))
        return;

    if (!request.firstPartyForCookies().isEmpty())
        MESSAGE_CHECK(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, request.firstPartyForCookies()));

    protect(NetworkProcess::singleton().downloadManager())->startDownload(m_sessionID, downloadID, request, topOrigin, isNavigatingToAppBoundDomain, advancedPrivacyProtections, suggestedName, fromDownloadAttribute, frameID, pageID, webProcessIdentifier());
}

void NetworkConnectionToWebProcess::loadCancelledDownloadRedirectRequestInFrame(const WebCore::ResourceRequest& request, const WebCore::FrameIdentifier& frameID, const WebCore::PageIdentifier& pageID)
{
    m_connection->send(Messages::NetworkProcessConnection::LoadCancelledDownloadRedirectRequestInFrame(request, frameID, pageID), 0);
}

void NetworkConnectionToWebProcess::convertMainResourceLoadToDownload(std::optional<WebCore::ResourceLoaderIdentifier> mainResourceLoadIdentifier, DownloadID downloadID, const ResourceRequest& request, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedTopOrigin, const ResourceResponse& response, std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain)
{
    std::optional<WebCore::SecurityOriginData> topOrigin;
    if (SecurityFlags::radar194000394()) {
        EXTRACT_WITH_MESSAGE_CHECK(checkedTopOrigin, untrustedTopOrigin, ProcessMayClaimFirstPartyForCookies { NetworkProcess::singleton(), m_webProcessIdentifier, ShouldCheckWithoutSiteIsolation::No });
        // Only a new download uses topOrigin, when there is no load to convert.
        // DownloadManager looks up a blob URL in the partition topOrigin names, and without one it skips the partition check.
        MESSAGE_CHECK(mainResourceLoadIdentifier || checkedTopOrigin || !request.url().protocolIsBlob());
        topOrigin = WTF::move(checkedTopOrigin);
    } else
        topOrigin = WTF::move(untrustedTopOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::DisabledBySecurityFlag);

    RELEASE_ASSERT(RunLoop::isMain());

    if (!consumeDownloadAuthorization(downloadID))
        return;

    if (!request.firstPartyForCookies().isEmpty())
        MESSAGE_CHECK(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, request.firstPartyForCookies()));

    if (!mainResourceLoadIdentifier) {
        protect(NetworkProcess::singleton().downloadManager())->startDownload(m_sessionID, downloadID, request, topOrigin, isNavigatingToAppBoundDomain, { });
        return;
    }

    RefPtr loader = m_networkResourceLoaders.get(*mainResourceLoadIdentifier);
    if (!loader) {
        // If we're trying to download a blob here loader can be null.
        return;
    }

    loader->convertToDownload(downloadID, request, response);
}

void NetworkConnectionToWebProcess::registerURLSchemesAsCORSEnabled(Vector<String>&& schemes)
{
    Ref registry = m_schemeRegistry;
    for (auto&& scheme : borrow(schemes))
        registry->registerURLSchemeAsCORSEnabled(connection(), WTF::move(scheme));
}

#if HAVE(IMAGEIO_CODEC_COMPARISON_TELEMETRY_HANDLER)
// WebContent process sandbox blocks analyticsd, so WCP intercepts and forwards ImageIO's codec
// comparison telemetry here to redirect it to Networking process, which then sends it to CoreAnalytics.
void NetworkConnectionToWebProcess::sendImageIOCodecComparisonTelemetry(String&& eventName, Vector<KeyValuePair<String, Variant<bool, int64_t, double, String>>>&& payload)
{
    if (m_sessionID.isEphemeral())
        return;

    static constexpr auto eventNamePrefix = "com.apple.imageio.codec-comparison."_s;
    static constexpr unsigned maximumStringLength = 128;
    // Strings are passed to C APIs, so an embedded NUL would truncate them (and make distinct keys collide).
    auto isValidString = [](const String& string) {
        return string.length() <= maximumStringLength && !string.contains('\0');
    };
    if (!eventName.startsWith(eventNamePrefix) || !isValidString(eventName) || !eventName.containsOnlyASCII()) {
        CONNECTION_RELEASE_LOG_ERROR(IPC, "sendImageIOCodecComparisonTelemetry: Ignoring event with unexpected name");
        return;
    }

    static constexpr size_t maximumPayloadSize = 64;
    if (payload.size() > maximumPayloadSize) {
        CONNECTION_RELEASE_LOG_ERROR(IPC, "sendImageIOCodecComparisonTelemetry: Ignoring event with %zu payload entries", payload.size());
        return;
    }

    for (auto& [key, value] : payload) {
        bool hasValidKey = !key.isEmpty() && isValidString(key);
        bool hasValidValue = WTF::switchOn(value, [&](const String& string) {
            return isValidString(string);
        }, [&](double doubleValue) {
            return std::isfinite(doubleValue);
        }, [](const auto&) {
            // Nothing to validate for the other types.
            return true;
        });
        if (!hasValidKey || !hasValidValue) {
            CONNECTION_RELEASE_LOG_ERROR(IPC, "sendImageIOCodecComparisonTelemetry: Ignoring event with invalid payload entry");
            return;
        }
    }

    auto sendEvent = analytics_send_event_lazyPtr();
    if (!sendEvent)
        return;

    // analytics_send_event_lazy() calls the builder synchronously, if at all, so it is safe for it to refer to the payload on the stack.
    auto* payloadPointer = &payload;
    sendEvent(makeUTF8CString(eventName).legacyCStringPointer(), ^xpc_object_t {
        xpc_object_t dictionary = xpc_dictionary_create_empty();
        for (auto& [key, value] : *payloadPointer) {
            auto keyUTF8 = makeUTF8CString(key);
            WTF::switchOn(value, [&](bool boolValue) {
                xpc_dictionary_set_bool(dictionary, keyUTF8.legacyCStringPointer(), boolValue);
            }, [&](int64_t integerValue) {
                xpc_dictionary_set_int64(dictionary, keyUTF8.legacyCStringPointer(), integerValue);
            }, [&](double doubleValue) {
                xpc_dictionary_set_double(dictionary, keyUTF8.legacyCStringPointer(), doubleValue);
            }, [&](const String& stringValue) {
                xpcDictionarySetString(dictionary, keyUTF8, makeUTF8CString(stringValue));
            });
        }
        return dictionary;
    });
}
#endif

static bool shouldTreatAsSameSite(const URL& firstParty, const URL& url)
{
#if PLATFORM(COCOA) || USE(SOUP)
    if (SecurityPolicy::shouldInheritSecurityOriginFromOwner(url))
        return true;

    return RegistrableDomain(firstParty) == RegistrableDomain(url);
#else
    return true;
#endif
}

bool NetworkConnectionToWebProcess::hostsDomain(const RegistrableDomain& domain) const
{
    // A URL without a registrable domain, such as a file: URL, has no site to check.
    return !m_hostedDomains || domain.isEmpty() || m_hostedDomains->contains(domain);
}

// An empty first party domain (such as about:blank) is acceptable at the IPC layer but does not permit cookie use,
// unless it is a file URL accessing cookies for another URL without a registrable domain.
static bool allowsCookieAccess(const URL& firstParty, const URL& url)
{
    // An invalid URL has no registrable domain to check, and it converts to a null platform URL.
    if (!url.isValid())
        return false;

    if (!RegistrableDomain(firstParty).isEmpty())
        return true;

    return firstParty.protocolIsFile() && RegistrableDomain(url).isEmpty();
}

auto NetworkConnectionToWebProcess::validateCookieAccess(ASCIILiteral messageName, const URL& firstParty, const URL& url, const SameSiteInfo* sameSiteInfo, std::optional<WebPageProxyIdentifier> webPageProxyID, AllowUnhostedURL allowUnhostedURL) -> CookieAccess
{
    if (!NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, firstParty))
        return CookieAccess::Terminate;

    // Deliberately not a MESSAGE_CHECK: a process can legitimately send a stale page identifier during page
    // teardown, and terminating it for that would be a regression.
    if (!NetworkProcess::singleton().allowsWebPageProxyIdentifier(m_webProcessIdentifier, webPageProxyID)) {
        CONNECTION_RELEASE_LOG_ERROR(IPC, "%" PUBLIC_LOG_STRING ": dropping request from process %" PRIu64 " for pageID not in allow-list", messageName, m_webProcessIdentifier.toUInt64());
        return CookieAccess::Disallow;
    }

    if (!allowsCookieAccess(firstParty, url))
        return CookieAccess::Disallow;

    // firstParty is not enough: under site isolation, a cross-site iframe's process is allowed its embedder as a
    // first party, so it could otherwise name the embedder's URL and get the embedder's own cookies.
    if (allowUnhostedURL == AllowUnhostedURL::No && !hostsDomain(RegistrableDomain { url })) {
        CONNECTION_RELEASE_LOG_ERROR(IPC, "%" PUBLIC_LOG_STRING ": Rejecting cookie access for a site this process does not host", messageName);
        return CookieAccess::Disallow;
    }

    if (sameSiteInfo && sameSiteInfo->isSameSite && !shouldTreatAsSameSite(firstParty, url)) {
        CONNECTION_RELEASE_LOG_ERROR(IPC, "%" PUBLIC_LOG_STRING ": Rejecting cookie access due to invalid sameSiteInfo", messageName);
        return CookieAccess::Disallow;
    }

    return CookieAccess::Allow;
}

void NetworkConnectionToWebProcess::cookiesForDOM(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, FrameIdentifier frameID, IncludeSecureCookies includeSecureCookies, WebPageProxyIdentifier webPageProxyID, CompletionHandler<void(String&& cookieString, bool secureCookiesAccessed)>&& completionHandler)
{
    auto access = validateCookieAccess("cookiesForDOM"_s, firstParty, url, &sameSiteInfo, webPageProxyID);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler({ }, false));
    if (access != CookieAccess::Allow)
        return completionHandler({ }, false);

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return completionHandler({ }, false);
    auto result = networkStorageSession->cookiesForDOM(firstParty, sameSiteInfo, url, frameID, webPageProxyID, includeSecureCookies, ApplyTrackingPrevention::Yes, NetworkProcess::singleton().shouldRelaxThirdPartyCookieBlockingForPage(webPageProxyID), NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url));
#if !RELEASE_LOG_DISABLED
    if (CheckedPtr session = networkSession()) {
        if (session->shouldLogCookieInformation())
            NetworkResourceLoader::logCookieInformation(*this, "NetworkConnectionToWebProcess::cookiesForDOM"_s, reinterpret_cast<const void*>(this), *networkStorageSession, firstParty, sameSiteInfo, url, emptyString(), frameID, webPageProxyID, std::nullopt);
    }
#endif
    completionHandler(WTF::move(result.first), result.second);
}

void NetworkConnectionToWebProcess::setCookiesFromDOM(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, FrameIdentifier frameID, const String& cookieString, RequiresScriptTrackingPrivacy requiresScriptTrackingPrivacy, WebPageProxyIdentifier webPageProxyID)
{
    auto access = validateCookieAccess("setCookiesFromDOM"_s, firstParty, url, &sameSiteInfo, webPageProxyID);
    MESSAGE_CHECK(access != CookieAccess::Terminate);
    if (access != CookieAccess::Allow)
        return;

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return;

    networkStorageSession->setCookiesFromDOM(firstParty, sameSiteInfo, url, frameID, webPageProxyID, ApplyTrackingPrevention::Yes, requiresScriptTrackingPrivacy, cookieString, NetworkProcess::singleton().shouldRelaxThirdPartyCookieBlockingForPage(webPageProxyID), NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url));
#if !RELEASE_LOG_DISABLED
    if (CheckedPtr session = networkSession()) {
        if (session->shouldLogCookieInformation())
            NetworkResourceLoader::logCookieInformation(*this, "NetworkConnectionToWebProcess::setCookiesFromDOM"_s, reinterpret_cast<const void*>(this), *networkStorageSession, firstParty, sameSiteInfo, url, emptyString(), frameID, webPageProxyID, std::nullopt);
    }
#endif
}

void NetworkConnectionToWebProcess::cookiesEnabledSync(const URL& firstParty, const URL& url, std::optional<FrameIdentifier> frameID, WebPageProxyIdentifier webPageProxyID, CompletionHandler<void(bool)>&& completionHandler)
{
    cookiesEnabled(firstParty, url, frameID, webPageProxyID, WTF::move(completionHandler));
}

void NetworkConnectionToWebProcess::cookiesEnabled(const URL& firstParty, const URL& url, std::optional<FrameIdentifier> frameID, WebPageProxyIdentifier webPageProxyID, CompletionHandler<void(bool)>&& completionHandler)
{
    auto access = validateCookieAccess("cookiesEnabled"_s, firstParty, url, nullptr, webPageProxyID);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler(false));
    if (access != CookieAccess::Allow)
        return completionHandler(false);

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession) {
        completionHandler(false);
        return;
    }

    networkStorageSession->addCookiesEnabledStateObserver(*this);
    completionHandler(networkStorageSession->cookiesEnabled(firstParty, url, frameID, webPageProxyID, NetworkProcess::singleton().shouldRelaxThirdPartyCookieBlockingForPage(webPageProxyID), NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url)));
}

// The only caller never passed frame, page or web page proxy identifiers, so relaxed third-party cookie blocking never applied here.
void NetworkConnectionToWebProcess::cookieRequestHeaderFieldValueDigest(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, IncludeSecureCookies includeSecureCookies, CompletionHandler<void(std::optional<SHA1::Digest>)>&& completionHandler)
{
    // Subresources are routinely cross-site. The reply is a salted digest, which shows whether url's cookies changed but not what they are.
    auto access = validateCookieAccess("cookieRequestHeaderFieldValueDigest"_s, firstParty, url, &sameSiteInfo, std::nullopt, AllowUnhostedURL::Yes);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler(std::nullopt));
    if (access != CookieAccess::Allow)
        return completionHandler(std::nullopt);

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return completionHandler(std::nullopt);
    auto result = networkStorageSession->cookieRequestHeaderFieldValue(firstParty, sameSiteInfo, url, std::nullopt, std::nullopt, includeSecureCookies, ApplyTrackingPrevention::Yes, WebCore::ShouldRelaxThirdPartyCookieBlocking::No, NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url));
    completionHandler(WebCore::computeCookieHeaderDigestForVary(result.first, NetworkProcess::singleton().cookieHeaderDigestSalt()));
}

void NetworkConnectionToWebProcess::getRawCookies(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, std::optional<FrameIdentifier> frameID, std::optional<WebPageProxyIdentifier> webPageProxyID, CompletionHandler<void(Vector<WebCore::Cookie>&&)>&& completionHandler)
{
    auto access = validateCookieAccess("getRawCookies"_s, firstParty, url, &sameSiteInfo, webPageProxyID);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler({ }));
    if (access != CookieAccess::Allow)
        return completionHandler({ });

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return completionHandler({ });
    Vector<WebCore::Cookie> result;
    networkStorageSession->getRawCookies(firstParty, sameSiteInfo, url, frameID, webPageProxyID, ApplyTrackingPrevention::Yes, NetworkProcess::singleton().shouldRelaxThirdPartyCookieBlockingForPage(webPageProxyID), result);
    completionHandler(WTF::move(result));
}

void NetworkConnectionToWebProcess::setRawCookie(const URL& firstParty, const URL& url, const WebCore::Cookie& cookie, ShouldPartitionCookie shouldPartitionCookie)
{
    auto access = validateCookieAccess("setRawCookie"_s, firstParty, url, nullptr, std::nullopt);
    MESSAGE_CHECK(access != CookieAccess::Terminate);
    MESSAGE_CHECK(RegistrableDomain::uncheckedCreateFromHost(cookie.domain).matches(firstParty));
    MESSAGE_CHECK(RegistrableDomain(url).matches(firstParty));
    if (access != CookieAccess::Allow)
        return;

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return;

    if (networkStorageSession->shouldBlockCookies(firstParty, url, std::nullopt, std::nullopt, ShouldRelaxThirdPartyCookieBlocking::No, NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url)))
        return;
#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
    networkStorageSession->setCookie(firstParty, cookie, shouldPartitionCookie);
#else
    UNUSED_PARAM(shouldPartitionCookie);
    networkStorageSession->setCookie(cookie, url, firstParty);
#endif
}

void NetworkConnectionToWebProcess::deleteCookie(const URL& firstParty, const URL& url, const String& cookieName, CompletionHandler<void()>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!firstParty.isEmpty() && firstParty.isValid(), completionHandler());
    MESSAGE_CHECK_COMPLETION(!url.isEmpty() && url.isValid(), completionHandler());
    MESSAGE_CHECK_COMPLETION(!cookieName.isEmpty(), completionHandler());
    auto access = validateCookieAccess("deleteCookie"_s, firstParty, url, nullptr, std::nullopt);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler());
    if (access != CookieAccess::Allow)
        return completionHandler();

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return completionHandler();
    if (networkStorageSession->shouldBlockCookies(firstParty, url, std::nullopt, std::nullopt, ShouldRelaxThirdPartyCookieBlocking::No, NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url)))
        return completionHandler();
    networkStorageSession->deleteCookie(firstParty, url, cookieName, WTF::move(completionHandler));
}

void NetworkConnectionToWebProcess::cookiesForDOMAsync(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, std::optional<WebCore::FrameIdentifier> frameID, IncludeSecureCookies includeSecureCookies, WebCore::CookieStoreGetOptions&& options, std::optional<WebPageProxyIdentifier> webPageProxyID, CompletionHandler<void(std::optional<Vector<WebCore::Cookie>>&&)>&& completionHandler)
{
    auto access = validateCookieAccess("cookiesForDOMAsync"_s, firstParty, url, &sameSiteInfo, webPageProxyID);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler(std::nullopt));
    if (access != CookieAccess::Allow)
        return completionHandler(std::nullopt);

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return completionHandler(std::nullopt);
    auto result = networkStorageSession->cookiesForDOMAsVector(firstParty, sameSiteInfo, url, frameID, webPageProxyID, includeSecureCookies, ApplyTrackingPrevention::Yes, NetworkProcess::singleton().shouldRelaxThirdPartyCookieBlockingForPage(webPageProxyID), NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url), WTF::move(options));
#if !RELEASE_LOG_DISABLED
    if (CheckedPtr session = networkSession()) {
        if (session->shouldLogCookieInformation())
            NetworkResourceLoader::logCookieInformation(*this, "NetworkConnectionToWebProcess::cookiesForDOMAsync"_s, reinterpret_cast<const void*>(this), *networkStorageSession, firstParty, sameSiteInfo, url, emptyString(), frameID, webPageProxyID, std::nullopt);
    }
#endif
    completionHandler(WTF::move(result));
}

void NetworkConnectionToWebProcess::setCookieFromDOMAsync(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, std::optional<FrameIdentifier> frameID, WebCore::Cookie&& cookie, RequiresScriptTrackingPrivacy requiresScriptTrackingPrivacy, std::optional<WebPageProxyIdentifier> webPageProxyID, CompletionHandler<void(bool)>&& completionHandler)
{
    auto access = validateCookieAccess("setCookieFromDOMAsync"_s, firstParty, url, &sameSiteInfo, webPageProxyID);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler(false));
    if (access != CookieAccess::Allow)
        return completionHandler(false);

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return completionHandler(false);

    auto result = networkStorageSession->setCookieFromDOM(firstParty, sameSiteInfo, url, frameID, webPageProxyID, ApplyTrackingPrevention::Yes, requiresScriptTrackingPrivacy, cookie, NetworkProcess::singleton().shouldRelaxThirdPartyCookieBlockingForPage(webPageProxyID), NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url));
#if !RELEASE_LOG_DISABLED
    if (CheckedPtr session = networkSession()) {
        if (session->shouldLogCookieInformation())
            NetworkResourceLoader::logCookieInformation(*this, "NetworkConnectionToWebProcess::setCookiesFromDOMAsync"_s, reinterpret_cast<const void*>(this), *networkStorageSession, firstParty, sameSiteInfo, url, emptyString(), frameID, webPageProxyID, std::nullopt);
    }
#endif
    completionHandler(result);
}

// Replies std::nullopt rather than an empty vector on failure, so that WebCookieCache does not cache it as "no cookies".
void NetworkConnectionToWebProcess::domCookiesForHost(const URL& url, CompletionHandler<void(std::optional<Vector<WebCore::Cookie>>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!url.host().isNull(), completionHandler(std::nullopt));
    auto access = validateCookieAccess("domCookiesForHost"_s, url, url, nullptr, std::nullopt);
    if (access != CookieAccess::Allow || RegistrableDomain(url).isEmpty())
        return completionHandler(std::nullopt);

    CheckedPtr networkStorageSession = storageSession();
    if (!networkStorageSession)
        return completionHandler(std::nullopt);

    completionHandler(networkStorageSession->domCookiesForHost(url));
}

#if HAVE(COOKIE_CHANGE_LISTENER_API)

void NetworkConnectionToWebProcess::subscribeToCookieChangeNotifications(const URL& url, const URL& firstParty, WebCore::FrameIdentifier frameID, WebPageProxyIdentifier webPageProxyID, CompletionHandler<void(bool)>&& completionHandler)
{
    auto access = validateCookieAccess("subscribeToCookieChangeNotifications"_s, firstParty, url, nullptr, webPageProxyID);
    MESSAGE_CHECK_COMPLETION(access != CookieAccess::Terminate, completionHandler(false));
    if (access != CookieAccess::Allow)
        return completionHandler({ });

    auto host = url.host().toString();
    MESSAGE_CHECK_COMPLETION(!host.isNull(), completionHandler(false));

    bool startedListening = false;
    if (CheckedPtr networkStorageSession = storageSession())
        startedListening = networkStorageSession->startListeningForCookieChangeNotifications(*this, url, firstParty, frameID, webPageProxyID, NetworkProcess::singleton().shouldRelaxThirdPartyCookieBlockingForPage(webPageProxyID), NetworkSession::isResourceFromKnownCrossSiteTracker(firstParty, url));

    if (startedListening)
        m_hostsWithCookieListeners.add(host);
    completionHandler(startedListening);
}

void NetworkConnectionToWebProcess::unsubscribeFromCookieChangeNotifications(const String& host)
{
    MESSAGE_CHECK(!host.isNull());

    bool removed = m_hostsWithCookieListeners.remove(host);
    ASSERT_UNUSED(removed, removed);

    if (CheckedPtr networkStorageSession = storageSession())
        networkStorageSession->stopListeningForCookieChangeNotifications(*this, HashSet<String> { host });
}

void NetworkConnectionToWebProcess::cookiesAdded(const String& host, const Vector<WebCore::Cookie>& cookies)
{
    m_connection->send(Messages::NetworkProcessConnection::CookiesAdded(host, cookies), 0);
}

void NetworkConnectionToWebProcess::cookiesDeleted(const String& host, const Vector<WebCore::Cookie>& cookies)
{
    m_connection->send(Messages::NetworkProcessConnection::CookiesDeleted(host, cookies), 0);
}

void NetworkConnectionToWebProcess::allCookiesDeleted()
{
    m_connection->send(Messages::NetworkProcessConnection::AllCookiesDeleted(), 0);
}

void NetworkConnectionToWebProcess::httpOnlyCookiesAdded(const String& host)
{
    m_connection->send(Messages::NetworkProcessConnection::HttpOnlyCookiesAdded(host), 0);
}

#endif

void NetworkConnectionToWebProcess::subscribeToStorageAccessPermissionChanges(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedTopFrameDomain, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedSubFrameDomain)
{
    auto topFrameDomain = WTF::move(untrustedTopFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    auto subFrameDomain = WTF::move(untrustedSubFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics())
            resourceLoadStatistics->startListeningForStorageAccessPermissionChanges(*this, WTF::move(topFrameDomain), WTF::move(subFrameDomain));
    }
}

void NetworkConnectionToWebProcess::unsubscribeFromStorageAccessPermissionChanges(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedTopFrameDomain, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedSubFrameDomain)
{
    auto topFrameDomain = WTF::move(untrustedTopFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    auto subFrameDomain = WTF::move(untrustedSubFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics())
            resourceLoadStatistics->stopListeningForStorageAccessPermissionChanges(*this, WTF::move(topFrameDomain), WTF::move(subFrameDomain));
    }
}

void NetworkConnectionToWebProcess::storageAccessPermissionChanged(const RegistrableDomain& topFrameDomain, const RegistrableDomain& subFrameDomain)
{
    m_connection->send(Messages::NetworkProcessConnection::StorageAccessPermissionChanged(topFrameDomain, subFrameDomain), 0);
}

void NetworkConnectionToWebProcess::cookieEnabledStateMayHaveChanged()
{
    m_connection->send(Messages::NetworkProcessConnection::UpdateCachedCookiesEnabled(), 0);
}

bool NetworkConnectionToWebProcess::isFilePathAllowed(const String& inputPath)
{
    String path = FileSystem::lexicallyNormal(inputPath.impl());
    String parentPath = FileSystem::parentPath(path.impl());
    while (parentPath != path) {
        if (m_allowedFilePaths.contains(path))
            return true;
        path = parentPath;
        parentPath = FileSystem::parentPath(path.impl());
    }
    return false;
}

static bool shouldCheckBlobFileAccess()
{
#if PLATFORM(COCOA)
    return WTF::linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::BlobFileAccessEnforcement) && !Quirks::shouldDisableBlobFileAccessEnforcement();
#else
    return true;
#endif
}

// FIXME: (rdar://176402219) The web process should not send file paths to the network process. File paths should come from the UI process.
void NetworkConnectionToWebProcess::registerInternalFileBlobURL(const URL& url, const String& path, const String& replacementPath, SandboxExtension::Handle&& extensionHandle, const String& contentType)
{
    MESSAGE_CHECK(!url.isEmpty());

    CheckedPtr session = networkSession();
    if (!session)
        return;
    if (blobFileAccessEnforcementEnabled() && shouldCheckBlobFileAccess())
        MESSAGE_CHECK(isFilePathAllowed(path));

#if PLATFORM(COCOA)
    // FIXME: Promote to MESSAGE_CHECK.
    if (!replacementPath.isEmpty() && !isFilePathAllowed(replacementPath)) {
        RELEASE_LOG_FAULT(Loading, "NetworkConnectionToWebProcess::registerInternalFileBlobURL replacementPath is not allowed");
        return;
    }
#else
    MESSAGE_CHECK(replacementPath.isEmpty() || isFilePathAllowed(replacementPath));
#endif

    m_blobURLs.add({ url, std::nullopt });
    session->blobRegistry().registerInternalFileBlobURL(url, BlobDataFileReferenceWithSandboxExtension::create(path, replacementPath, SandboxExtension::create(WTF::move(extensionHandle))), contentType);
}

void NetworkConnectionToWebProcess::registerInternalBlobURL(const URL& url, Vector<BlobPart>&& blobParts, const String& contentType)
{
    MESSAGE_CHECK(!url.isEmpty());
    CheckedPtr session = networkSession();
    if (!session)
        return;

    m_blobURLs.add({ url, std::nullopt });
    session->blobRegistry().registerInternalBlobURL(url, WTF::move(blobParts), contentType);
}

void NetworkConnectionToWebProcess::registerBlobURL(const URL& url, const URL& srcURL, PolicyContainer&& policyContainer, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedTopOrigin)
{
    MESSAGE_CHECK(!url.isEmpty());
    std::optional<WebCore::SecurityOriginData> topOrigin;
    if (SecurityFlags::radar194000394()) {
        EXTRACT_WITH_MESSAGE_CHECK(checkedTopOrigin, untrustedTopOrigin, ProcessMayClaimFirstPartyForCookies { NetworkProcess::singleton(), m_webProcessIdentifier, ShouldCheckWithoutSiteIsolation::No });
        // BlobRegistryImpl does not check the partition of a public blob URL without a top origin.
        MESSAGE_CHECK(BlobURL::isInternalURL(url) || checkedTopOrigin);
        topOrigin = WTF::move(checkedTopOrigin);
    } else
        topOrigin = WTF::move(untrustedTopOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::DisabledBySecurityFlag);

    CheckedPtr session = networkSession();
    if (!session)
        return;

    m_blobURLs.add({ url, topOrigin });
    session->blobRegistry().registerBlobURL(url, srcURL, WTF::move(policyContainer), topOrigin);
}

void NetworkConnectionToWebProcess::registerInternalBlobURLOptionallyFileBacked(URL&& url, URL&& srcURL, const String& fileBackedPath, String&& contentType)
{
    MESSAGE_CHECK(!url.isEmpty() && !srcURL.isEmpty() && !fileBackedPath.isEmpty());
    CheckedPtr session = networkSession();
    if (!session)
        return;

    RefPtr<BlobDataFileReference> file;
    if (!blobFileAccessEnforcementEnabled() || !shouldCheckBlobFileAccess() || isFilePathAllowed(fileBackedPath))
        file = BlobDataFileReferenceWithSandboxExtension::create(fileBackedPath);
    else if (!session->blobRegistry().blobDataFromURL(srcURL)) {
        CONNECTION_RELEASE_LOG_ERROR(Loading, "registerInternalBlobURLOptionallyFileBacked: refusing to back a blob with a file path this process is not allowed, and srcURL is not registered");
        return;
    }

    m_blobURLs.add({ url, std::nullopt });
    session->blobRegistry().registerInternalBlobURLOptionallyFileBacked(url, srcURL, WTF::move(file), contentType, { });
}

void NetworkConnectionToWebProcess::registerInternalBlobURLForSlice(const URL& url, const URL& srcURL, int64_t start, int64_t end, const String& contentType)
{
    MESSAGE_CHECK(!url.isEmpty());
    CheckedPtr session = networkSession();
    if (!session)
        return;

    m_blobURLs.add({ url, std::nullopt });
    session->blobRegistry().registerInternalBlobURLForSlice(url, srcURL, start, end, contentType);
}

void NetworkConnectionToWebProcess::unregisterBlobURL(const URL& url, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedTopOrigin)
{
    MESSAGE_CHECK(!url.isEmpty());
    std::optional<WebCore::SecurityOriginData> topOrigin;
    if (SecurityFlags::radar194000394()) {
        EXTRACT_WITH_MESSAGE_CHECK(checkedTopOrigin, untrustedTopOrigin, ProcessMayClaimFirstPartyForCookies { NetworkProcess::singleton(), m_webProcessIdentifier, ShouldCheckWithoutSiteIsolation::No });
        // BlobRegistryImpl does not check the partition of a public blob URL without a top origin.
        MESSAGE_CHECK(BlobURL::isInternalURL(url) || checkedTopOrigin);
        topOrigin = WTF::move(checkedTopOrigin);
    } else
        topOrigin = WTF::move(untrustedTopOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::DisabledBySecurityFlag);

    CheckedPtr session = networkSession();
    if (!session)
        return;

    m_blobURLs.remove({ url, topOrigin });
    session->blobRegistry().unregisterBlobURL(url, topOrigin);
}

void NetworkConnectionToWebProcess::registerBlobURLHandle(const URL& url, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedTopOrigin)
{
    MESSAGE_CHECK(!url.isEmpty());
    // FIXME: Validate this. ProcessMayClaimFirstPartyForCookies cannot be used yet since it would break a legitimate scenario
    // when a navigation to a blob URL ends up in a new process but the navigated frame's process names the initiator's top
    // origin (from the old process). See PolicyChecker::extendBlobURLLifetimeIfNecessary.
    auto topOrigin = WTF::move(untrustedTopOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    CheckedPtr session = networkSession();
    if (!session)
        return;

    m_blobURLHandles.add({ url, topOrigin });
    session->blobRegistry().registerBlobURLHandle(url, topOrigin);
}

void NetworkConnectionToWebProcess::unregisterBlobURLHandle(const URL& url, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedTopOrigin)
{
    MESSAGE_CHECK(!url.isEmpty());
    // FIXME: Validate this. ProcessMayClaimFirstPartyForCookies cannot be used yet since it would break a legitimate scenario
    // when a navigation to a blob URL ends up in a new process but the navigated frame's process names the initiator's top
    // origin (from the old process). See PolicyChecker::extendBlobURLLifetimeIfNecessary.
    auto topOrigin = WTF::move(untrustedTopOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    CheckedPtr session = networkSession();
    if (!session)
        return;

    m_blobURLHandles.remove({ url, topOrigin });
    session->blobRegistry().unregisterBlobURLHandle(url, topOrigin);
}

bool NetworkConnectionToWebProcess::ownsBlobURL(const URL& url) const
{
    ASSERT(!url.isEmpty());
    if (url.isEmpty())
        return false;

    return m_blobURLs.contains({ url, std::nullopt }) || m_blobURLHandles.contains({ url, std::nullopt });
}

CompletionHandlerCallingScope NetworkConnectionToWebProcess::retainBlobURLsWhileMessageIsInFlight(const Vector<URL>& blobURLs)
{
    CheckedPtr session = networkSession();
    if (!session || blobURLs.isEmpty())
        return { };

    Vector<URL> retainedBlobURLs;
    for (auto& url : borrow(blobURLs)) {
        if (!ownsBlobURL(url) || !session->blobRegistry().blobDataFromURL(url))
            continue;
        session->blobRegistry().registerBlobURLHandle(url, std::nullopt);
        retainedBlobURLs.append(url);
    }
    if (retainedBlobURLs.isEmpty())
        return { };

    return CompletionHandlerCallingScope { [sessionID = m_sessionID, retainedBlobURLs = WTF::move(retainedBlobURLs)] {
        CheckedPtr session = NetworkProcess::singleton().networkSession(sessionID);
        if (!session)
            return;
        for (auto& url : borrow(retainedBlobURLs))
            session->blobRegistry().unregisterBlobURLHandle(url, std::nullopt);
    } };
}

void NetworkConnectionToWebProcess::blobType(const URL& url, CompletionHandler<void(String&&)>&& completionHandler)
{
    CheckedPtr session = networkSession();
    completionHandler(session ? session->blobRegistry().blobType(url) : String { emptyString() });
}

void NetworkConnectionToWebProcess::blobSize(const URL& url, CompletionHandler<void(uint64_t)>&& completionHandler)
{
    CheckedPtr session = networkSession();
    completionHandler(session ? session->blobRegistry().blobSize(url) : 0);
}

void NetworkConnectionToWebProcess::writeBlobsToTemporaryFilesForIndexedDB(const Vector<String>& blobURLs, CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession();
    if (!session)
        return completionHandler({ });

    MESSAGE_CHECK_COMPLETION(!session->sessionID().isEphemeral(), completionHandler({ }));

    Vector<Ref<BlobDataFileReference>> fileReferences;
    for (auto& url : borrow(blobURLs))
        fileReferences.appendVector(session->blobRegistry().filesInBlob({ { }, url.impl() }));

    for (auto& file : borrow(fileReferences))
        file->prepareForFileAccess();

    session->blobRegistry().writeBlobsToTemporaryFilesForIndexedDB(blobURLs, [this, protectedThis = Ref { *this }, fileReferences = WTF::move(fileReferences), completionHandler = WTF::move(completionHandler)](Vector<String>&& filePaths) mutable {
        for (auto& file : borrow(fileReferences))
            file->revokeFileAccess();

        if (CheckedPtr session = networkSession())
            session->storageManager().registerTemporaryBlobFilePaths(Ref { m_connection }, filePaths);

        // Web process might create Blob with these files during index key generation.
        for (auto& path : borrow(filePaths))
            allowAccessToFile(path);

        completionHandler(WTF::move(filePaths));
    });
}

void NetworkConnectionToWebProcess::registerBlobPathForTesting(const String& path, CompletionHandler<void()>&& completion)
{
    if (!allowTestOnlyIPC())
        return completion();
    allowAccessToFile(path);
    completion();
}

void NetworkConnectionToWebProcess::generalStoragePathForTesting(CompletionHandler<void(String&&)>&& completion)
{
    CheckedPtr session = networkSession();
    if (!session)
        return completion({ });
    completion(String { session->storageManager().path() });
}

void NetworkConnectionToWebProcess::allowAccessToFile(const String& path)
{
    m_allowedFilePaths.add(FileSystem::lexicallyNormal(path.impl()));
}

void NetworkConnectionToWebProcess::setCaptureExtraNetworkLoadMetricsEnabled(bool enabled)
{
    m_captureExtraNetworkLoadMetricsEnabled = enabled;
    if (m_captureExtraNetworkLoadMetricsEnabled)
        return;

    m_networkLoadInformationByID.clear();
    for (auto& loader : m_networkResourceLoaders.values())
        loader->disableExtraNetworkLoadMetricsCapture();
}

void NetworkConnectionToWebProcess::clearPageSpecificData(PageIdentifier pageID)
{
    if (CheckedPtr session = networkSession())
        protect(session->networkLoadScheduler())->clearPageData(pageID);
}

void NetworkConnectionToWebProcess::removeStorageAccessForFrame(FrameIdentifier frameID, WebPageProxyIdentifier webPageProxyID)
{
    if (CheckedPtr storageSession = NetworkProcess::singleton().storageSession(m_sessionID))
        storageSession->removeStorageAccessForFrame(frameID, webPageProxyID);
}

void NetworkConnectionToWebProcess::logUserInteraction(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedDomain)
{
    auto domain = WTF::move(untrustedDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (!NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, domain)) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics())
            resourceLoadStatistics->logUserInteraction(WTF::move(domain), [] { });
    }
}

// Validate that the WebContent process is not setting fields it has no authority over. The WCP-side ResourceLoadObserver
// never populates these; only the network grocess grant/classification paths should write them.
static bool resourceLoadStatisticsContainsOnlyObservableFields(const ResourceLoadStatistics& statistics)
{
    return statistics.storageAccessUnderTopFrameDomains.isEmpty()
        && !statistics.grandfathered
        && !statistics.isPrevalentResource
        && !statistics.isVeryPrevalentResource
        && !statistics.dataRecordsRemoved
        && !statistics.timesAccessedAsFirstPartyDueToUserInteraction
        && !statistics.timesAccessedAsFirstPartyDueToStorageAccessAPI;
}

void NetworkConnectionToWebProcess::resourceLoadStatisticsUpdated(Vector<ResourceLoadStatistics>&& statistics, CompletionHandler<void()>&& completionHandler)
{
    for (auto& statistic : borrow(statistics))
        MESSAGE_CHECK_COMPLETION(resourceLoadStatisticsContainsOnlyObservableFields(statistic), completionHandler());

    if (CheckedPtr networkSession = this->networkSession()) {
        if (networkSession->sessionID().isEphemeral()) {
            completionHandler();
            return;
        }
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics()) {
            resourceLoadStatistics->resourceLoadStatisticsUpdated(WTF::move(statistics), WTF::move(completionHandler));
            return;
        }
    }
    completionHandler();
}

void NetworkConnectionToWebProcess::hasStorageAccess(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedSubFrameDomain, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedTopFrameDomain, FrameIdentifier frameID, WebPageProxyIdentifier webPageProxyID, CompletionHandler<void(bool)>&& completionHandler)
{
    auto subFrameDomain = WTF::move(untrustedSubFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    auto topFrameDomain = WTF::move(untrustedTopFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics()) {
            resourceLoadStatistics->hasStorageAccess(WTF::move(subFrameDomain), WTF::move(topFrameDomain), frameID, webPageProxyID, WTF::move(completionHandler));
            return;
        }
        CheckedRef { *storageSession() }->hasCookies(subFrameDomain, WTF::move(completionHandler));
        return;
    }

    completionHandler(false);
}

void NetworkConnectionToWebProcess::requestStorageAccess(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedSubFrameDomain, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedTopFrameDomain, FrameIdentifier frameID, WebPageProxyIdentifier webPageProxyID, StorageAccessScope scope, HasUserGestureOrNoUserGestureRequired hasUserGestureOrNoUserGestureRequired, CompletionHandler<void(WebCore::RequestStorageAccessResult result)>&& completionHandler)
{
    auto subFrameDomain = WTF::move(untrustedSubFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    auto topFrameDomain = WTF::move(untrustedTopFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics()) {
            resourceLoadStatistics->requestStorageAccess(WTF::move(subFrameDomain), WTF::move(topFrameDomain), frameID, webPageProxyID, scope, hasUserGestureOrNoUserGestureRequired, WTF::move(completionHandler));
            return;
        }
    }

    completionHandler({ WebCore::StorageAccessWasGranted::Yes, WebCore::StorageAccessPromptWasShown::No, scope, topFrameDomain, subFrameDomain });
}

void NetworkConnectionToWebProcess::queryStorageAccessPermission(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedSubFrameDomain, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedTopFrameDomain, std::optional<WebPageProxyIdentifier> webPageProxyID, CompletionHandler<void(WebCore::PermissionState)>&& completionHandler)
{
    auto subFrameDomain = WTF::move(untrustedSubFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    auto topFrameDomain = WTF::move(untrustedTopFrameDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics()) {
            resourceLoadStatistics->queryStorageAccessPermission(WTF::move(subFrameDomain), WTF::move(topFrameDomain), webPageProxyID, WTF::move(completionHandler));
            return;
        }
    }

    completionHandler(PermissionState::Denied);
}

void NetworkConnectionToWebProcess::setLoginStatus(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedDomain, IsLoggedIn loggedInStatus, std::optional<WebCore::LoginStatus>&& lastAuthentication, CompletionHandler<void()>&& completionHandler)
{
    auto domain = WTF::move(untrustedDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (isLoginStatusAPIRequiresWebAuthnEnabled() && !lastAuthentication) {
        auto umanagedAuthentication = LoginStatus::create(domain, emptyString(), WebCore::LoginStatus::CredentialTokenType::HTTPStateToken, WebCore::LoginStatus::AuthenticationType::Unmanaged, WebCore::LoginStatus::TimeToLiveAuthentication);
        if (umanagedAuthentication.hasException())
            return completionHandler();
        lastAuthentication = umanagedAuthentication.releaseReturnValue();
    }

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics()) {
            resourceLoadStatistics->setLoginStatus(WTF::move(domain), loggedInStatus, WTF::move(lastAuthentication), WTF::move(completionHandler));
            return;
        }
    }
    completionHandler();
}

void NetworkConnectionToWebProcess::isLoggedIn(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedDomain, CompletionHandler<void(bool)>&& completionHandler)
{
    auto domain = WTF::move(untrustedDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics()) {
            resourceLoadStatistics->isLoggedIn(WTF::move(domain), WTF::move(completionHandler));
            return;
        }
    }
    completionHandler(false);
}

void NetworkConnectionToWebProcess::storageAccessQuirkForTopFrameDomain(URL&& topFrameURL, CompletionHandler<void(Vector<RegistrableDomain>)>&& completionHandler)
{
    completionHandler(WebCore::storageAccessQuirkForTopFrameDomain(topFrameURL));
}

void NetworkConnectionToWebProcess::requestStorageAccessUnderOpener(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedDomainInNeedOfStorageAccess, WebPageProxyIdentifier openerWebPageProxyID, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedOpenerDomain)
{
    auto domainInNeedOfStorageAccess = WTF::move(untrustedDomainInNeedOfStorageAccess).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    auto openerDomain = WTF::move(untrustedOpenerDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    MESSAGE_CHECK(NetworkProcess::singleton().allowsFirstPartyForCookies(m_webProcessIdentifier, domainInNeedOfStorageAccess));

    if (CheckedPtr networkSession = this->networkSession()) {
        if (RefPtr resourceLoadStatistics = networkSession->resourceLoadStatistics())
            resourceLoadStatistics->requestStorageAccessUnderOpener(WTF::move(domainInNeedOfStorageAccess), openerWebPageProxyID, WTF::move(openerDomain));
    }
}

void NetworkConnectionToWebProcess::addOriginAccessAllowListEntry(const String& sourceOrigin, const String& destinationProtocol, const String& destinationHost, bool allowDestinationSubdomains)
{
    SecurityPolicy::addOriginAccessAllowlistEntry(SecurityOrigin::createFromString(sourceOrigin).get(), destinationProtocol, destinationHost, allowDestinationSubdomains);
}

void NetworkConnectionToWebProcess::removeOriginAccessAllowListEntry(const String& sourceOrigin, const String& destinationProtocol, const String& destinationHost, bool allowDestinationSubdomains)
{
    SecurityPolicy::removeOriginAccessAllowlistEntry(SecurityOrigin::createFromString(sourceOrigin).get(), destinationProtocol, destinationHost, allowDestinationSubdomains);
}

void NetworkConnectionToWebProcess::resetOriginAccessAllowLists()
{
    SecurityPolicy::resetOriginAccessAllowlists();
}

std::optional<NetworkActivityTracker> NetworkConnectionToWebProcess::startTrackingResourceLoad(PageIdentifier pageID, WebCore::ResourceLoaderIdentifier resourceID, bool isTopResource)
{
    if (m_sessionID.isEphemeral())
        return std::nullopt;

    // Either get the existing root activity tracker for this page or create a
    // new one if this is the main resource.

    size_t rootActivityIndex;
    if (isTopResource) {
        // If we're loading a page from the top, make sure any tracking of
        // previous activity for this page is stopped.

        stopAllNetworkActivityTrackingForPage(pageID);

        rootActivityIndex = m_networkActivityTrackers.size();
        m_networkActivityTrackers.constructAndAppend(pageID);
        m_networkActivityTrackers[rootActivityIndex].networkActivity.start();

#if HAVE(NW_ACTIVITY)
        ASSERT(m_networkActivityTrackers[rootActivityIndex].networkActivity.getPlatformObject());
#endif
    } else {
        rootActivityIndex = findRootNetworkActivity(pageID);

        // This could happen if the Networking process crashes, taking its
        // previous state with it.
        if (rootActivityIndex == notFound)
            return std::nullopt;

#if HAVE(NW_ACTIVITY)
        ASSERT(m_networkActivityTrackers[rootActivityIndex].networkActivity.getPlatformObject());
#endif
    }

    // Create a tracker for the loading of the new resource, setting the root
    // activity tracker as its parent.

    size_t newActivityIndex = m_networkActivityTrackers.size();
    m_networkActivityTrackers.constructAndAppend(pageID, resourceID);
#if HAVE(NW_ACTIVITY)
    ASSERT(m_networkActivityTrackers[newActivityIndex].networkActivity.getPlatformObject());
#endif

    Borrow borrowedActivityTrackers = m_networkActivityTrackers;
    auto& newActivityTracker = borrowedActivityTrackers[newActivityIndex];
    newActivityTracker.networkActivity.setParent(m_networkActivityTrackers[rootActivityIndex].networkActivity);
    newActivityTracker.networkActivity.start();
    newActivityTracker.isTopResource = isTopResource;

    return newActivityTracker.networkActivity;
}

void NetworkConnectionToWebProcess::stopTrackingResourceLoad(WebCore::ResourceLoaderIdentifier resourceID, NetworkActivityTracker::CompletionCode code)
{
    auto itemIndex = findNetworkActivityTracker(resourceID);
    if (itemIndex == notFound)
        return;

    bool isTopResource = m_networkActivityTrackers[itemIndex].isTopResource;
    auto pageID = m_networkActivityTrackers[itemIndex].pageID;
    m_networkActivityTrackers[itemIndex].networkActivity.complete(code);
    m_networkActivityTrackers.removeAt(itemIndex);

    if (isTopResource && code != NetworkActivityTracker::CompletionCode::Success)
        stopAllNetworkActivityTrackingForPage(pageID, code);
}

void NetworkConnectionToWebProcess::stopAllNetworkActivityTracking()
{
    for (auto& activityTracker : borrow(m_networkActivityTrackers))
        activityTracker.networkActivity.complete(NetworkActivityTracker::CompletionCode::Cancel);

    m_networkActivityTrackers.clear();
    m_lastRootActivityCompletionCodesForTesting.clear();
}

void NetworkConnectionToWebProcess::stopAllNetworkActivityTrackingForPage(PageIdentifier pageID, NetworkActivityTracker::CompletionCode rootCompletionCode)
{
    for (auto& activityTracker : borrow(m_networkActivityTrackers)) {
        if (activityTracker.pageID == pageID) {
            auto code = activityTracker.isRootActivity ? rootCompletionCode : NetworkActivityTracker::CompletionCode::Cancel;
            activityTracker.networkActivity.complete(code);
            if (activityTracker.isRootActivity)
                m_lastRootActivityCompletionCodesForTesting.set(pageID, code);
        }
    }

    m_networkActivityTrackers.removeAllMatching([&](const auto& activityTracker) {
        return activityTracker.pageID == pageID;
    });

    // Note: We clear m_lastRootActivityCompletionCodesForTesting in browsingContextRemoved
    // instead of here so that it exists long enough for the test infrastructure
    // to read it.
}

auto NetworkConnectionToWebProcess::lastRootActivityCompletionCodeForTesting(PageIdentifier pageID) const -> std::optional<NetworkActivityTracker::CompletionCode>
{
    auto it = m_lastRootActivityCompletionCodesForTesting.find(pageID);
    if (it == m_lastRootActivityCompletionCodesForTesting.end())
        return std::nullopt;
    return it->value;
}

size_t NetworkConnectionToWebProcess::findRootNetworkActivity(PageIdentifier pageID)
{
    return m_networkActivityTrackers.findIf([&](const auto& item) {
        return item.isRootActivity && item.pageID == pageID;
    });
}

size_t NetworkConnectionToWebProcess::findNetworkActivityTracker(WebCore::ResourceLoaderIdentifier resourceID)
{
    return m_networkActivityTrackers.findIf([&](const auto& item) {
        return item.resourceID == resourceID;
    });
}

void NetworkConnectionToWebProcess::establishSharedWorkerContextConnection(WebPageProxyIdentifier, IPC::Untrusted<WebCore::Site>&& untrustedSite, WebCore::CrossOriginEmbedderPolicyValue crossOriginEmbedderPolicy, CompletionHandler<void()>&& completionHandler)
{
    auto site = WTF::move(untrustedSite).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    CONNECTION_RELEASE_LOG(SharedWorker, "establishSharedWorkerContextConnection:");
    if (CheckedPtr session = networkSession()) {
        MESSAGE_CHECK_COMPLETION(protect(NetworkProcess::singleton())->allowsFirstPartyForCookies(webProcessIdentifier(), site.domain()), completionHandler());
        if (CheckedPtr swServer = session->sharedWorkerServer())
            m_sharedWorkerContextConnection = WebSharedWorkerServerToContextConnection::create(*this, WTF::move(site), *swServer, crossOriginEmbedderPolicy);
    }
    completionHandler();
}

void NetworkConnectionToWebProcess::establishSharedWorkerServerConnection()
{
    if (m_sharedWorkerConnection || m_isClosed)
        return;

    CheckedPtr session = networkSession();
    if (!session)
        return;

    CONNECTION_RELEASE_LOG(SharedWorker, "establishSharedWorkerServerConnection:");

    CheckedRef server = session->ensureSharedWorkerServer();
    auto connection = WebSharedWorkerServerConnection::create(server.get(), m_connection.get(), m_webProcessIdentifier);

    m_sharedWorkerConnection = connection;
    server->addConnection(WTF::move(connection));
}

void NetworkConnectionToWebProcess::closeSharedWorkerContextConnection()
{
    CONNECTION_RELEASE_LOG(SharedWorker, "closeSharedWorkerContextConnection:");
    m_sharedWorkerContextConnection = nullptr;
}

void NetworkConnectionToWebProcess::unregisterSharedWorkerConnection()
{
    CONNECTION_RELEASE_LOG(SharedWorker, "unregisterSharedWorkerConnection:");
    if (RefPtr connection = std::exchange(m_sharedWorkerConnection, nullptr)) {
        if (CheckedPtr server = connection->server())
            server->removeConnection(connection->webProcessIdentifier());
    }
}

void NetworkConnectionToWebProcess::sharedWorkerServerToContextConnectionIsNoLongerNeeded()
{
    CONNECTION_RELEASE_LOG(SharedWorker, "sharedWorkerServerToContextConnectionIsNoLongerNeeded:");
    protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::RemoteWorkerContextConnectionNoLongerNeeded { RemoteWorkerType::SharedWorker, webProcessIdentifier() }, 0);

    m_sharedWorkerContextConnection = nullptr;
}

WebSharedWorkerServerConnection* NetworkConnectionToWebProcess::sharedWorkerConnection()
{
    if (!m_sharedWorkerConnection)
        establishSharedWorkerServerConnection();
    return m_sharedWorkerConnection.get();
}

void NetworkConnectionToWebProcess::unregisterSWConnection()
{
    auto connection = std::exchange(m_swConnection, nullptr);
    if (!connection)
        return;

    auto identifier = connection->identifier();
    if (RefPtr swServer = connection->server())
        swServer->removeConnection(identifier);
}

void NetworkConnectionToWebProcess::establishSWServerConnection()
{
    if (m_swConnection || m_isClosed)
        return;

    CheckedPtr session = networkSession();
    if (!session)
        return;

    Ref server = session->ensureSWServer();
    Ref connection = WebSWServerConnection::create(*this, server, m_connection.get(), m_webProcessIdentifier);

    m_swConnection = connection.get();
    server->addConnection(WTF::move(connection));
}

void NetworkConnectionToWebProcess::establishSWContextConnection(WebPageProxyIdentifier webPageProxyID, IPC::Untrusted<WebCore::Site>&& untrustedSite, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier, WebCore::CrossOriginEmbedderPolicyValue crossOriginEmbedderPolicy, CompletionHandler<void()>&& completionHandler)
{
    auto site = WTF::move(untrustedSite).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    CheckedPtr session = networkSession();

    if (session) {
        Ref swServer = session->ensureSWServer();
        MESSAGE_CHECK_COMPLETION(protect(NetworkProcess::singleton())->allowsFirstPartyForCookies(webProcessIdentifier(), site.domain()), completionHandler());

        // FIXME: We should MESSAGE_CHECK m_swContextConnection.

        if (!swServer->hasPendingConnectionDomain({ site.domain(), crossOriginEmbedderPolicy })) {
            CONNECTION_RELEASE_LOG(ServiceWorker, "NetworkConnectionToWebProcess::establishSWContextConnection is called while its server is not requesting for a context connection");
            completionHandler();
            return;
        }

        ASSERT(!m_swContextConnection);
        if (m_swContextConnection) {
            CONNECTION_RELEASE_LOG_ERROR(ServiceWorker, "NetworkConnectionToWebProcess::establishSWContextConnection is called with an existing context connection");
            closeSWContextConnection();
        }

        m_swContextConnection = WebSWServerToContextConnection::create(*this, webPageProxyID, WTF::move(site), serviceWorkerPageIdentifier, swServer, crossOriginEmbedderPolicy);
    }
    completionHandler();
}

void NetworkConnectionToWebProcess::closeSWContextConnection()
{
    if (RefPtr connection = std::exchange(m_swContextConnection, nullptr))
        connection->stop();
}

void NetworkConnectionToWebProcess::terminateIdleServiceWorkers()
{
    if (RefPtr connection = m_swContextConnection)
        connection->terminateIdleServiceWorkers();
}

void NetworkConnectionToWebProcess::serviceWorkerServerToContextConnectionNoLongerNeeded()
{
    CONNECTION_RELEASE_LOG(ServiceWorker, "serviceWorkerServerToContextConnectionNoLongerNeeded: WebProcess no longer useful for running service workers");
    protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::RemoteWorkerContextConnectionNoLongerNeeded { RemoteWorkerType::ServiceWorker, webProcessIdentifier() }, 0);
    closeSWContextConnection();
}

void NetworkConnectionToWebProcess::terminateSWContextConnectionDueToUnresponsiveness()
{
    protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::ProcessHasUnresponseServiceWorker { webProcessIdentifier() }, 0);
    closeSWContextConnection();
}

WebSWServerConnection* NetworkConnectionToWebProcess::swConnection()
{
    if (!m_swConnection)
        establishSWServerConnection();
    return m_swConnection.get();
}

void NetworkConnectionToWebProcess::createNewMessagePortChannel(const MessagePortIdentifier& port1, const MessagePortIdentifier& port2)
{
    // Both ports clearly should originate from this web process.
    MESSAGE_CHECK(port1.processIdentifier == m_webProcessIdentifier);
    MESSAGE_CHECK(port2.processIdentifier == m_webProcessIdentifier);

    m_processEntangledPorts.add(port1);
    m_processEntangledPorts.add(port2);
    protect(NetworkProcess::singleton().messagePortChannelRegistry())->didCreateMessagePortChannel(port1, port2);
}

void NetworkConnectionToWebProcess::entangleLocalPortInThisProcessToRemote(const MessagePortIdentifier& local, const MessagePortIdentifier& remote)
{
    CheckedRef registry = NetworkProcess::singleton().messagePortChannelRegistry();

    // A MessageChannel created on a stopped ScriptExecutionContext skips the CreateNewMessagePortChannel
    // IPC, but still sends Disentangle/Entangle for the ensuing transfer.
    // Allow a missing channel here, as there's no state to protect or verify.
    RefPtr channel = registry->existingChannelContainingPort(local);
    if (!channel)
        return;

    // Ports can be transferred to another process (cross origin) or within the same process.
    // Even in same process transfers they can be disentangled before being reentangled.
    // Allow for either case here.
    MESSAGE_CHECK(registry->claimPendingTransferDestination(local, m_webProcessIdentifier)
        || registry->claimPendingTransferOrigin(local, m_webProcessIdentifier));

    MESSAGE_CHECK(channel->includesPort(remote));

    // The local port must currently be in transit (no current owner).
    MESSAGE_CHECK(!channel->processForPort(local));

    m_processEntangledPorts.add(local);
    registry->didEntangleLocalToRemote(local, remote, m_webProcessIdentifier);

    if (channel->hasAnyMessagesPendingOrInFlight())
        m_connection->send(Messages::NetworkProcessConnection::MessagesAvailableForPort(local), 0);
}

void NetworkConnectionToWebProcess::messagePortDisentangled(const MessagePortIdentifier& port)
{
    CheckedRef registry = NetworkProcess::singleton().messagePortChannelRegistry();
    RefPtr channel = registry->existingChannelContainingPort(port);
    if (channel)
        MESSAGE_CHECK(channel->processForPort(port) == m_webProcessIdentifier);

    m_processEntangledPorts.remove(port);
    registry->didDisentangleMessagePort(port);

    // Record that this process is the legitimate origin for any subsequent message that carries this port.
    if (channel)
        registry->recordPendingTransferOrigin(port, m_webProcessIdentifier);
}

void NetworkConnectionToWebProcess::messagePortClosed(const MessagePortIdentifier& port)
{
    CheckedRef registry = NetworkProcess::singleton().messagePortChannelRegistry();
    if (RefPtr channel = registry->existingChannelContainingPort(port))
        MESSAGE_CHECK(channel->processForPort(port) == m_webProcessIdentifier);

    m_processEntangledPorts.remove(port);
    registry->didCloseMessagePort(port, MessagePortStatus::Closed);
}

MessageBatchIdentifier NetworkConnectionToWebProcess::nextMessageBatchIdentifier(CompletionHandler<void()>&& deliveryCallback)
{
    auto identifier = MessageBatchIdentifier::generate();
    ASSERT(!m_messageBatchDeliveryCompletionHandlers.contains(identifier));
    m_messageBatchDeliveryCompletionHandlers.add(identifier, WTF::move(deliveryCallback));
    return identifier;
}

void NetworkConnectionToWebProcess::takeAllMessagesForPort(const MessagePortIdentifier& port, CompletionHandler<void(Vector<MessageWithMessagePorts>&&, std::optional<MessageBatchIdentifier>)>&& callback)
{
    CheckedRef registry = NetworkProcess::singleton().messagePortChannelRegistry();
    RefPtr channel = registry->existingChannelContainingPort(port);

    // The channel may have been closed, or the port may have been disentangled (e.g. mid-transfer to
    // another process), concurrently with this request. This commonly happens while a worker process is
    // being torn down and relaunched, when a takeAllMessagesForPort() may have already been dispatched
    // from a worker thread. Such races are benign, so return no messages rather than treating the
    // message as invalid and terminating the sending WebContent process.
    std::optional<WebCore::ProcessIdentifier> entangledProcess;
    if (channel)
        entangledProcess = channel->processForPort(port);
    if (!entangledProcess)
        return callback({ }, std::nullopt);

    // A WebContent process may only receive messages for ports entangled to it. A request for a port
    // currently entangled to a *different* process indicates a misbehaving process and is treated as invalid.
    MESSAGE_CHECK_COMPLETION(*entangledProcess == m_webProcessIdentifier, callback({ }, std::nullopt));

    registry->takeAllMessagesForPort(port, [this, protectedThis = Ref { *this }, callback = WTF::move(callback)](Vector<MessageWithMessagePorts>&& messages, CompletionHandler<void()>&& deliveryCallback) mutable {
        // Now that the receiving process has been authenticated and is about to take possession,
        // record the destination for any ports being transferred so the receiver can entangle them.
        CheckedRef registry = NetworkProcess::singleton().messagePortChannelRegistry();
        Vector<WebCore::ImageBufferTransferIdentifier> transferIdentifiers;
        for (auto& message : borrow(messages)) {
            for (auto& transferredPort : borrow(message.transferredPorts))
                registry->recordPendingTransferDestination(transferredPort.first, m_webProcessIdentifier);
            if (RefPtr serializedValue = message.message)
                transferIdentifiers.appendVector(serializedValue->transferredImageBufferIdentifiers());
        }

        // This process brokers the handover but has no GPU process connection, so the UI process
        // performs it. Not waited for: the recipient can claim the buffers either way, since they
        // were deposited before being sent.
        if (!transferIdentifiers.isEmpty())
            protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::HandOverTransferredImageBuffers(WTF::move(transferIdentifiers), m_webProcessIdentifier), 0);

        callback(WTF::move(messages), nextMessageBatchIdentifier(WTF::move(deliveryCallback)));
    });
}

void NetworkConnectionToWebProcess::didDeliverMessagePortMessages(MessageBatchIdentifier messageBatchIdentifier)
{
    // Null check only necessary for rare condition where network process crashes during message port connection establishment.
    if (auto callback = m_messageBatchDeliveryCompletionHandlers.take(messageBatchIdentifier))
        callback();
}

void NetworkConnectionToWebProcess::postMessageToRemote(MessageWithMessagePorts&& message, const MessagePortIdentifier& port, Vector<URL>&& blobURLs)
{
    for (auto& url : borrow(blobURLs))
        MESSAGE_CHECK(!url.isEmpty());

    CheckedRef registry = NetworkProcess::singleton().messagePortChannelRegistry();
    RefPtr channel = registry->existingChannelContainingPort(port);
    if (!channel) {
        // The message is dropped, so the ports it carries will never be entangled.
        registry->didDropMessageFromProcess(WTF::move(message.transferredPorts), m_webProcessIdentifier);
        return;
    }

    // The caller must own at least one port belonging to this channel.
    auto otherPort = (channel->port1() == port) ? channel->port2() : channel->port1();
    MESSAGE_CHECK(channel->processForPort(otherPort) == m_webProcessIdentifier
        || channel->processForPort(port) == m_webProcessIdentifier);

    // Each transferred port must have been disentangled by this same web process.
    // It's invalid to be transfering a port this web process doesn't even own.
    for (auto& transferredPort : borrow(message.transferredPorts))
        MESSAGE_CHECK(registry->claimPendingTransferOrigin(transferredPort.first, m_webProcessIdentifier));

    if (registry->didPostMessageToRemote(WTF::move(message), port, retainBlobURLsWhileMessageIsInFlight(blobURLs))) {
        if (auto destinationProcess = channel->processForPort(port)) {
            if (RefPtr connectionToWebProcess = NetworkProcess::singleton().webProcessConnection(*destinationProcess))
                connectionToWebProcess->m_connection->send(Messages::NetworkProcessConnection::MessagesAvailableForPort(port), 0);
        }
    }
}

void NetworkConnectionToWebProcess::flushNetworkProcessIPC(CompletionHandler<void()>&& callback)
{
    callback();
}

void NetworkConnectionToWebProcess::broadcastConsoleMessage(JSC::MessageSource source, JSC::MessageLevel level, const String& message)
{
    m_connection->send(Messages::NetworkProcessConnection::BroadcastConsoleMessage(source, level, message), 0);
}

void NetworkConnectionToWebProcess::dropNonSerializableInProcessCache(WebCore::ProcessIdentifier originProcess, WebCore::NonSerializedDataIdentifier identifier)
{
    if (RefPtr connection = NetworkProcess::singleton().webProcessConnection(originProcess))
        connection->m_connection->send(Messages::NetworkProcessConnection::DropNonSerializableInProcessCache(identifier), 0);
}

void NetworkConnectionToWebProcess::setResourceLoadSchedulingMode(WebCore::PageIdentifier pageIdentifier, WebCore::LoadSchedulingMode mode)
{
    CheckedPtr session = networkSession();
    if (!session)
        return;

    protect(session->networkLoadScheduler())->setResourceLoadSchedulingMode(pageIdentifier, mode);
}

void NetworkConnectionToWebProcess::prioritizeResourceLoads(const Vector<WebCore::ResourceLoaderIdentifier>& loadIdentifiers)
{
    CheckedPtr session = networkSession();
    if (!session)
        return;

    Vector<Ref<NetworkLoad>> loads;
    for (auto identifier : borrow(loadIdentifiers)) {
        RefPtr loader = m_networkResourceLoaders.get(identifier);
        if (!loader)
            continue;

        if (RefPtr networkLoad = loader->networkLoad())
            loads.append(networkLoad.releaseNonNull());
    }

    protect(session->networkLoadScheduler())->prioritizeLoads(loads);
}

RefPtr<NetworkResourceLoader> NetworkConnectionToWebProcess::takeNetworkResourceLoader(WebCore::ResourceLoaderIdentifier resourceLoadIdentifier)
{
    return m_networkResourceLoaders.take(resourceLoadIdentifier);
}

void NetworkConnectionToWebProcess::adoptNetworkResourceLoader(WebCore::ResourceLoaderIdentifier resourceLoadIdentifier, Ref<NetworkResourceLoader>&& loader)
{
    m_networkResourceLoaders.add(resourceLoadIdentifier, WTF::move(loader));
}

#if ENABLE(WK_WEB_EXTENSIONS)
void NetworkConnectionToWebProcess::enableWebExtensionResourceLoadMessagesForPage(WebPageProxyIdentifier pageID)
{
    for (Ref loader : m_networkResourceLoaders.values()) {
        if (loader->webPageProxyID() == pageID)
            loader->enableWebExtensionResourceLoadMessages();
    }
}
#endif

#if ENABLE(CONTENT_FILTERING)
void NetworkConnectionToWebProcess::installMockContentFilter(WebCore::MockContentFilterSettings&& settings)
{
    MockContentFilterSettings::singleton() = WTF::move(settings);
}
#endif

void NetworkConnectionToWebProcess::useRedirectionForCurrentNavigation(WebCore::ResourceLoaderIdentifier identifier, WebCore::ResourceResponse&& response)
{
    MESSAGE_CHECK(response.isRedirection());
    RefPtr loader = m_networkResourceLoaders.get(identifier);
    if (!loader)
        return;
    MESSAGE_CHECK(loader->isMainFrameLoad());
    loader->useRedirectionForCurrentNavigation(WTF::move(response));
}

#if ENABLE(DECLARATIVE_WEB_PUSH)
void NetworkConnectionToWebProcess::navigatorSubscribeToPushService(URL&& scopeURL, Vector<uint8_t>&& applicationServerKey, CompletionHandler<void(std::expected<WebCore::PushSubscriptionData, WebCore::ExceptionData>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession();
    if (!session) {
        completionHandler(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No active network session"_s }));
        return;
    }

    auto registrableDomain = RegistrableDomain(scopeURL);
    session->notificationManager().subscribeToPushService(WTF::move(scopeURL), WTF::move(applicationServerKey), [weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler), registrableDomain = WTF::move(registrableDomain)](auto&& result) mutable {
        RefPtr protectedThis = weakThis;
        if (RefPtr resourceLoadStatistics = protectedThis && protectedThis->networkSession() ? protectedThis->networkSession()->resourceLoadStatistics() : nullptr; result && resourceLoadStatistics) {
            return resourceLoadStatistics->setMostRecentWebPushInteractionTime(WTF::move(registrableDomain), [result = WTF::move(result), completionHandler = WTF::move(completionHandler)]() mutable {
                completionHandler(WTF::move(result));
            });
        }
        completionHandler(WTF::move(result));
    });
}

void NetworkConnectionToWebProcess::navigatorUnsubscribeFromPushService(URL&& scopeURL, const PushSubscriptionIdentifier& subscriptionIdentifier, CompletionHandler<void(std::expected<bool, WebCore::ExceptionData>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession();
    if (!session) {
        completionHandler(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No active network session"_s }));
        return;
    }

    session->notificationManager().unsubscribeFromPushService(WTF::move(scopeURL), subscriptionIdentifier, WTF::move(completionHandler));

}

void NetworkConnectionToWebProcess::navigatorGetPushSubscription(URL&& scopeURL, CompletionHandler<void(std::expected<std::optional<WebCore::PushSubscriptionData>, WebCore::ExceptionData>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession();
    if (!session) {
        completionHandler(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No active network session"_s }));
        return;
    }

    session->notificationManager().getPushSubscription(WTF::move(scopeURL), WTF::move(completionHandler));
}

void NetworkConnectionToWebProcess::navigatorGetPushPermissionState(URL&& scopeURL, CompletionHandler<void(std::expected<uint8_t, WebCore::ExceptionData>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession();
    if (!session) {
        completionHandler(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No active network session"_s }));
        return;
    }

    session->notificationManager().getPermissionState(SecurityOriginData::fromURL(scopeURL), [completionHandler = WTF::move(completionHandler)](WebCore::PushPermissionState state) mutable {
        completionHandler(static_cast<uint8_t>(state));
    });
}
#endif // ENABLE(DECLARATIVE_WEB_PUSH)

void NetworkConnectionToWebProcess::initializeWebTransportSession(WebTransportSessionIdentifier identifier, URL&& url, WebCore::WebTransportOptions&& options, Vector<KeyValuePair<String, String>>&& additionalHeaders, WebPageProxyIdentifier&& pageID, IPC::Untrusted<WebCore::ClientOrigin>&& untrustedClientOrigin, CompletionHandler<void(std::optional<WebCore::WebTransportConnectionInfo>&&)>&& completionHandler)
{
    auto clientOrigin = WTF::move(untrustedClientOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (!url.isValid()
        || !portAllowed(url)
        || isIPAddressDisallowed(url)
        || m_networkTransportSessions.contains(identifier)
        || !defaultWebTransportEnabled())
        return completionHandler(std::nullopt);

    MESSAGE_CHECK_COMPLETION(areValidWebTransportHeaders(additionalHeaders), completionHandler(std::nullopt));

    RefPtr session = NetworkTransportSession::create(*this, identifier, WTF::move(url), WTF::move(options), WTF::move(additionalHeaders), WTF::move(pageID), WTF::move(clientOrigin));
    if (!session)
        return completionHandler(std::nullopt);
    session->initialize(WTF::move(completionHandler));
    m_networkTransportSessions.set(identifier, session.releaseNonNull());
}

void NetworkConnectionToWebProcess::destroyWebTransportSession(WebTransportSessionIdentifier identifier)
{
    m_networkTransportSessions.remove(identifier);
}

void NetworkConnectionToWebProcess::clearFrameLoadRecordsForStorageAccess(WebCore::FrameIdentifier frameID)
{
    m_localNetworkAccessFrameRecords.remove(frameID);
    if (CheckedPtr session = networkSession()) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->clearFrameLoadRecordsForStorageAccess(frameID);
    }
}

bool NetworkConnectionToWebProcess::isAlwaysOnLoggingAllowed() const
{
    return m_sessionID.isAlwaysOnLoggingAllowed() || m_sharedPreferencesForWebProcess.allowPrivacySensitiveOperationsInNonPersistentDataStores;
}

bool NetworkConnectionToWebProcess::compressionDictionaryEnabled()
{
    if (!m_sharedPreferencesForWebProcess.compressionDictionaryEnabled)
        return false;
    CheckedPtr networkSession = this->networkSession();
    return networkSession && networkSession->hasCompressionDictionarySupport();
}

void NetworkConnectionToWebProcess::updateSharedPreferencesForWebProcess(SharedPreferencesForWebProcess&& sharedPreferencesForWebProcess)
{
    m_sharedPreferencesForWebProcess = WTF::move(sharedPreferencesForWebProcess);
#if ENABLE(SCRIPT_SOURCE_PROFILING)
    NetworkScriptSourceProfiler::sharedPreferencesDidChange(m_sharedPreferencesForWebProcess);
#endif
    if (CheckedPtr session = networkSession())
        session->storageManager().updateSharedPreferencesForConnection(m_connection, m_sharedPreferencesForWebProcess);
}

#if ENABLE(CONTENT_EXTENSIONS)
void NetworkConnectionToWebProcess::shouldOffloadIFrameForHost(const String& host, CompletionHandler<void(bool)>&& completionHandler)
{
    CONNECTION_RELEASE_LOG(ResourceMonitoring, "shouldOffloadIFrameForHost: (host=%" SENSITIVE_LOG_STRING ")", host);
    if (CheckedPtr session = networkSession())
        protect(session->resourceMonitorThrottler())->tryAccess(host, ContinuousApproximateTime::now(), WTF::move(completionHandler));
    else
        completionHandler(false);
}
#endif

#if ENABLE(SCRIPT_SOURCE_PROFILING)
void NetworkConnectionToWebProcess::profileScriptSources(Vector<ProfiledScriptSource>&& sources)
{
    MESSAGE_CHECK(!m_sessionID.isEphemeral());

    if (!sharedPreferencesForWebProcessValue().scriptSourceProfilingEnabled)
        return;

    MESSAGE_CHECK(sources.size() <= maximumProfiledScriptSourcesPerMessage);
    size_t characters = 0;
    for (auto& source : sources) {
        MESSAGE_CHECK(source.originalSize >= source.source.length());
        MESSAGE_CHECK(!source.source.isEmpty() && source.source.length() <= maximumProfiledSourceLength());
        MESSAGE_CHECK(source.sourceURL.length() <= maximumProfiledURLLength());
        MESSAGE_CHECK(source.pageURL.length() <= maximumProfiledURLLength());
        MESSAGE_CHECK(source.frameURL.length() <= maximumProfiledURLLength());
        characters += source.sourceURL.length() + source.source.length() + source.pageURL.length() + source.frameURL.length();
        MESSAGE_CHECK(characters <= maximumProfiledScriptSourceCharactersPerMessage());
    }

    NetworkScriptSourceProfiler::profileIfAllowed(*this, WTF::move(sources));
}
#endif

#if ENABLE(IPC_TESTING_API)
#if PLATFORM(COCOA)
void NetworkConnectionToWebProcess::webProcessAuditTokenForTesting(CompletionHandler<void(Vector<uint32_t>&&)>&& completionHandler)
{
    Vector<uint32_t> values;
    if (m_webProcessAuditToken)
        values = Vector<uint32_t>(std::span<const uint32_t> { m_webProcessAuditToken->val });
    completionHandler(WTF::move(values));
}
#endif

#if ENABLE(SCRIPT_SOURCE_PROFILING)
void NetworkConnectionToWebProcess::profiledScriptSourcesForTesting(CompletionHandler<void(String&&)>&& completionHandler)
{
    m_isKeepingProfiledScriptsForTesting = true;
    StringBuilder builder;
    builder.append('[');
    bool isFirst = true;
    for (auto& json : std::exchange(m_profiledScriptsForTesting, { })) {
        if (!std::exchange(isFirst, false))
            builder.append(',');
        builder.append(json);
    }
    builder.append(']');
    completionHandler(String { builder.toString() });
}

void NetworkConnectionToWebProcess::keepProfiledScriptForTesting(String&& json)
{
    if (m_isKeepingProfiledScriptsForTesting && m_profiledScriptsForTesting.size() < 1000)
        m_profiledScriptsForTesting.append(WTF::move(json));
}
#endif

void NetworkConnectionToWebProcess::takeInvalidMessageStringForTesting(CompletionHandler<void(String&&)>&& callback)
{
    String error = connection().takeErrorString();
    if (error.isNull())
        error = emptyString();
    callback(WTF::move(error));
}

void NetworkConnectionToWebProcess::addSyntheticParkedLoaderForTesting(NetworkResourceLoadIdentifier identifier, WebCore::ProcessIdentifier destination, CompletionHandler<void(bool)>&& reply)
{
    CheckedPtr session = networkSession();
    if (!session) {
        reply(false);
        return;
    }
    reply(session->addSyntheticLoaderAwaitingWebProcessTransferForTesting(identifier, destination));
}

void NetworkConnectionToWebProcess::removeSyntheticParkedLoaderForTesting(NetworkResourceLoadIdentifier identifier, CompletionHandler<void()>&& reply)
{
    if (CheckedPtr session = networkSession())
        session->removeSyntheticLoaderAwaitingWebProcessTransferForTesting(identifier);
    reply();
}
#endif

} // namespace WebKit

#undef CONNECTION_RELEASE_LOG
#undef CONNECTION_RELEASE_LOG_ERROR
#undef MESSAGE_CHECK_COMPLETION
#undef MESSAGE_CHECK
#undef MESSAGE_CHECK_WITH_RETURN_VALUE
#undef EXTRACT_WITH_MESSAGE_CHECK
