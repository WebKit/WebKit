/*
 * Copyright (C) 2012-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Shopify Inc. All rights reserved.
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

#pragma once

#include "DownloadID.h"
#include "MessageSender.h"
#include "NetworkCache.h"
#include "NetworkConnectionToWebProcess.h"
#include "NetworkLoadClient.h"
#include "NetworkResourceLoadIdentifier.h"
#include "NetworkResourceLoadParameters.h"
#include "PrivateRelayed.h"
#include "ServiceWorkerTimingInfo.h"
#include <WebCore/ContentFilterClient.h>
#include <WebCore/ContentFilterUnblockHandler.h>
#include <WebCore/ContentSecurityPolicyClient.h>
#include <WebCore/CrossOriginAccessControl.h>
#include <WebCore/NetworkLoadMetrics.h>
#include <WebCore/PrivateClickMeasurement.h>
#include <WebCore/ReportingClient.h>
#include <WebCore/ResourceError.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/SWServerRegistration.h>
#include <WebCore/SecurityPolicyViolationEvent.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/Timer.h>
#include <wtf/Deque.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Variant.h>
#include <wtf/WeakPtr.h>

namespace IPC {
class SharedBufferReference;
}

namespace WebCore {
class BlobDataFileReference;
class ContentFilter;
class ContentSecurityPolicy;
class FormData;
enum class IPAddressSpace : uint8_t;
class LinkHeader;
class PendingStreamState;
class Report;
class ResourceRequest;
}

namespace WebKit {

class NetworkConnectionToWebProcess;
class NetworkLoad;
class NetworkLoadChecker;
class NetworkStorageSession;
class ServiceWorkerFetchTask;
class WebSWServerConnection;

enum class NegotiatedLegacyTLS : bool;
enum class ViolationReportType : uint8_t;

struct ResourceLoadInfo;

namespace NetworkCache {
class Entry;
}

class NetworkResourceLoader final
    : public RefCounted<NetworkResourceLoader>
    , public NetworkLoadClient
    , public IPC::MessageSender
    , public WebCore::ContentSecurityPolicyClient
    , public WebCore::CrossOriginAccessControlCheckDisabler
#if ENABLE(CONTENT_FILTERING)
    , public WebCore::ContentFilterClient
#endif
    , public WebCore::ReportingClient {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(NetworkResourceLoader);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(NetworkResourceLoader);
public:
    USING_CAN_MAKE_WEAKPTR(NetworkLoadClient);

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    static Ref<NetworkResourceLoader> create(NetworkResourceLoadParameters&& parameters, NetworkConnectionToWebProcess& connection, CompletionHandler<void(const WebCore::ResourceError&, const WebCore::ResourceResponse, Vector<uint8_t>&&)>&& reply = nullptr)
    {
        return adoptRef(*new NetworkResourceLoader(WTF::move(parameters), connection, WTF::move(reply)));
    }
    virtual ~NetworkResourceLoader();

    const WebCore::ResourceRequest& originalRequest() const LIFETIME_BOUND { return m_parameters.request; }

    NetworkLoad* networkLoad() const LIFETIME_BOUND { return m_networkLoad.get(); }
    NetworkLoadChecker& networkLoadChecker() const LIFETIME_BOUND { return m_networkLoadChecker.get(); }

    void start();
    void abort();

    void transferToNewWebProcess(NetworkConnectionToWebProcess&, const NetworkResourceLoadParameters&);

    // Message handlers.
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&);

    void continueWillSendRequest(WebCore::ResourceRequest&&, bool isAllowedToAskUserForCredentials, CompletionHandler<void(WebCore::ResourceRequest&&)>&&);

    void pendingStreamAppendData(IPC::SharedBufferReference&&);
    void pendingStreamEnd();
    void pendingStreamError();

    WebCore::PendingStreamState* pendingStreamState() const LIFETIME_BOUND { return m_pendingStreamState.get(); }

    void setResponse(WebCore::ResourceResponse&& response) { m_response = WTF::move(response); }
    const WebCore::ResourceResponse& response() const LIFETIME_BOUND { return m_response; }
    void didReceiveServiceWorkerResponse(WebCore::ResourceResponse&&, bool needsContinueDidReceiveResponseMessage);
    void didFinishServiceWorkerLoad();

    NetworkConnectionToWebProcess& connectionToWebProcess() const LIFETIME_BOUND { return m_connection; }
    PAL::SessionID sessionID() const { return m_connection->sessionID(); }
    WebCore::ResourceLoaderIdentifier coreIdentifier() const { return *m_parameters.identifier; }
    WebCore::FrameIdentifier frameID() const { return m_parameters.webFrameID; }
    WebCore::PageIdentifier pageID() const { return m_parameters.webPageID; }
    WebPageProxyIdentifier webPageProxyID() const { return m_parameters.webPageProxyID; }
#if ENABLE(WK_WEB_EXTENSIONS)
    void enableWebExtensionResourceLoadMessages() { m_parameters.pageNeedsWebExtensionResourceLoadMessages = true; }
#endif
    const NetworkResourceLoadParameters& parameters() const LIFETIME_BOUND { return m_parameters; }
    NetworkResourceLoadIdentifier identifier() const { return m_resourceLoadID; }
    const URL& firstResponseURL() const LIFETIME_BOUND { return m_firstResponseURL; }
    const URL& contextURLForReport() const LIFETIME_BOUND;

    NetworkCache::GlobalFrameID globalFrameID() { return { webPageProxyID(), pageID(), frameID() }; }

    struct SynchronousLoadData;

    // NetworkLoadClient.
    void didSendData(uint64_t bytesSent, uint64_t totalBytesToBeSent) final;
    bool isSynchronous() const final;
    bool isAllowedToAskUserForCredentials() const final;
    void willSendRedirectedRequest(WebCore::ResourceRequest&&, WebCore::ResourceRequest&& redirectRequest, WebCore::ResourceResponse&&, CompletionHandler<void(WebCore::ResourceRequest&&)>&&) final;
    void didReceiveInformationalResponse(WebCore::ResourceResponse&&) final;
    void didReceiveResponse(WebCore::ResourceResponse&&, PrivateRelayed, ResponseCompletionHandler&&) final;
    void didReceiveBuffer(const WebCore::FragmentedSharedBuffer&) final;
    void didFinishLoading(const WebCore::NetworkLoadMetrics&) final;
    void didFailLoading(const WebCore::ResourceError&) final;
    void didBlockAuthenticationChallenge() final;
    void didReceiveChallenge(const WebCore::AuthenticationChallenge&) final;
    bool shouldCaptureExtraNetworkLoadMetrics() const final;

#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    // Releases the pipeline claimed by didReceiveResponse(), then delivers what was deferred behind that response if it
    // was accepted, or drops it if it was not.
    void responseProcessingCompleted(WebCore::PolicyAction);
    // Replays the messages that were deferred while waiting for ContinueDidReceiveResponse.
    void deliverDeferredMessages();
    // Drops any deferred messages on teardown, answering their still-pending completion handlers with Ignore.
    void cancelDeferredMessages();
    // Cancels the load when the WebProcess is too slow (or refuses) to answer ContinueDidReceiveResponse.
    void failDueToExcessiveDeferredMessages();
#endif

    // CrossOriginAccessControlCheckDisabler
    bool crossOriginAccessControlCheckEnabled() const override;
        
    void convertToDownload(DownloadID, const WebCore::ResourceRequest&, const WebCore::ResourceResponse&);

    bool isMainResource() const { return m_parameters.request.requester() == WebCore::ResourceRequestRequester::Main; }
    bool isMainFrameLoad() const { return isMainResource() && m_parameters.frameAncestorOrigins.isEmpty(); }
    bool isMainResourcePrefetch() const
    {
        return !isMainResource()
            && m_parameters.options.mode == WebCore::FetchOptions::Mode::Navigate
            && m_parameters.options.destination == WebCore::FetchOptions::Destination::Document
            && !m_parameters.isInitiatorPrefetch;
    }
    bool needsContinueDidReceiveResponseMessage() const { return isMainResource() || isMainResourcePrefetch(); }
    bool isCrossOriginPrefetch() const;

#if !RELEASE_LOG_DISABLED
    static bool shouldLogCookieInformation(NetworkConnectionToWebProcess&, PAL::SessionID);
    static void logCookieInformation(NetworkConnectionToWebProcess&, ASCIILiteral label, const void* loggedObject, const NetworkStorageSession&, const URL& firstParty, const WebCore::SameSiteInfo&, const URL&, const String& referrer, std::optional<WebCore::FrameIdentifier>, std::optional<WebPageProxyIdentifier>, std::optional<WebCore::ResourceLoaderIdentifier>);
#endif

    void disableExtraNetworkLoadMetricsCapture() { m_shouldCaptureExtraNetworkLoadMetrics = false; }

    bool isKeptAlive() const { return m_isKeptAlive; }

    void consumeSandboxExtensionsIfNeeded();

    void startWithServiceWorker();
    void serviceWorkerDidNotHandle(ServiceWorkerFetchTask*);
    void setServiceWorkerRegistration(WebCore::SWServerRegistration& serviceWorkerRegistration) { m_serviceWorkerRegistration = serviceWorkerRegistration; }
    NODELETE void setWorkerStart(MonotonicTime);

    NODELETE void setWorkerRouterEvaluationStart(MonotonicTime);
    NODELETE void setWorkerCacheLookupStart(MonotonicTime);
    NODELETE void setWorkerMatchedRouterSource(WebCore::RouterSourceEnum);
    NODELETE void setWorkerFinalRouterSource(WebCore::RouterSourceEnum);

    std::optional<WebCore::ResourceError> doCrossOriginOpenerHandlingOfResponse(const WebCore::ResourceResponse&);
    std::optional<WebCore::ResourceError> doCrossOriginEmbedderPolicyHandlingOfNavigationResponse(const WebCore::ResourceResponse&);
    void recordLocalNetworkAccessFrame(NetworkConnectionToWebProcess&, const WebCore::ResourceResponse&);
    void addPendingClientSettings(NetworkConnectionToWebProcess&, const WebCore::ResourceResponse&);
    void checkLocalNetworkAccess(const WebCore::ResourceRequest&, const URL& currentURL, WebCore::IPAddressSpace connectionAddressSpace, CompletionHandler<void(std::optional<WebCore::ResourceError>)>&&);
    void continueDidReceiveResponseAfterLocalNetworkAccessCheck(PrivateRelayed, ResourceLoadInfo&&, ResponseCompletionHandler&&);
    void continueDidRetrieveCacheEntryAfterLocalNetworkAccessCheck(std::unique_ptr<NetworkCache::Entry>);
    void sendDidReceiveResponseWithPotentialProcessSwap(const WebCore::ResourceResponse&, PrivateRelayed, bool needsContinueDidReceiveResponseMessage);
    bool shouldConsiderProcessSwapForDocumentIsolationPolicy(const WebCore::ResourceResponse&) const;
    void failWhileHandlingResponse(const WebCore::ResourceError&);
    void setResolvedCNAMEChainIfNeeded(WebCore::ResourceResponse&) const;
    void removeResolvedCNAMEChainIfNotNeeded(WebCore::ResourceResponse&) const;

    NODELETE bool isAppInitiated();

#if ENABLE(CONTENT_FILTERING)
    bool continueAfterServiceWorkerReceivedData(const WebCore::SharedBuffer&);
    bool continueAfterServiceWorkerReceivedResponse(const WebCore::ResourceResponse&);
    void serviceWorkerDidFinish();
#endif

    void willSendServiceWorkerRedirectedRequest(WebCore::ResourceRequest&&, WebCore::ResourceRequest&& redirectRequest, WebCore::ResourceResponse&&);

    void useRedirectionForCurrentNavigation(WebCore::ResourceResponse&&);

private:
    NetworkResourceLoader(NetworkResourceLoadParameters&&, NetworkConnectionToWebProcess&, CompletionHandler<void(const WebCore::ResourceError&, const WebCore::ResourceResponse, Vector<uint8_t>&&)>&&);

    // IPC::MessageSender
    IPC::Connection* messageSenderConnection() const override;
    uint64_t messageSenderDestinationID() const override { return m_parameters.identifier->toUInt64(); }

#if ENABLE(CONTENT_FILTERING)
    // ContentFilterClient
    void dataReceivedThroughContentFilter(const WebCore::SharedBuffer&) final;
    WebCore::ResourceError contentFilterDidBlock(WebCore::ContentFilterUnblockHandler&&, String&& unblockRequestDeniedScript) final;
    void cancelMainResourceLoadForContentFilter(const WebCore::ResourceError&) final;
    void handleProvisionalLoadFailureFromContentFilter(const URL& blockedPageURL, WebCore::SubstituteData&&) final;
#if HAVE(WEBCONTENTRESTRICTIONS)
#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    String webContentRestrictionsConfigurationPath() const final;
#endif
    URL mainDocumentURL() const final { return m_parameters.mainDocumentURL; }
#endif
#endif

    void processClearSiteDataHeader(const WebCore::ResourceResponse&, CompletionHandler<void()>&&);
    void processUseAsDictionaryHeader(const WebCore::ResourceResponse&);
    void storeCompressionDictionaryIfNeeded(const WebCore::ResourceResponse&, RefPtr<WebCore::FragmentedSharedBuffer>&&);

    bool canUseCache(const WebCore::ResourceRequest&) const;
    bool canUseCachedRedirect(const WebCore::ResourceRequest&) const;
    WebCore::StoredCredentialsPolicy storedCredentialsPolicy() const;

    void tryStoreAsCacheEntry();
    void retrieveCacheEntry(const WebCore::ResourceRequest&);
    void retrieveCacheEntryInternal(std::unique_ptr<NetworkCache::Entry>&&, WebCore::ResourceRequest&&);
    void didRetrieveCacheEntry(std::unique_ptr<NetworkCache::Entry>);
    void sendResultForCacheEntry(std::unique_ptr<NetworkCache::Entry>);
    void validateCacheEntry(WebCore::ResourceRequest&&, std::unique_ptr<NetworkCache::Entry>);
    void dispatchWillSendRequestForCacheEntry(WebCore::ResourceRequest&&, std::unique_ptr<NetworkCache::Entry>&&);

    bool shouldInterruptLoadForXFrameOptions(const String&, const URL&);
    bool shouldInterruptLoadForCSPFrameAncestorsOrXFrameOptions(const WebCore::ResourceResponse&);
    bool shouldInterruptNavigationForCrossOriginEmbedderPolicy(const WebCore::ResourceResponse&);
    bool shouldInterruptWorkerLoadForCrossOriginEmbedderPolicy(const WebCore::ResourceResponse&);

    enum class FirstLoad : bool { No, Yes };
    void startNetworkLoad(WebCore::ResourceRequest&&, FirstLoad);
    bool shouldFetchWithCompressionDictionary(const WebCore::ResourceRequest&) const;
    void continueStartNetworkLoad(WebCore::ResourceRequest&&, NetworkLoadParameters&&);
    void restartNetworkLoad(WebCore::ResourceRequest&&, CompletionHandler<void(WebCore::ResourceRequest&&)>&&);
    void continueDidReceiveResponse();
    void didReceiveMainResourceResponse(const WebCore::ResourceResponse&);

    enum class LoadResult {
        Unknown,
        Success,
        Failure,
        Cancel
    };
    void cleanup(LoadResult);
    
    void platformDidReceiveResponse(const WebCore::ResourceResponse&);

    void startBufferingTimerIfNeeded();
    void bufferingTimerFired();
    void sendBuffer(const WebCore::FragmentedSharedBuffer&);

    void consumeSandboxExtensions();
    void invalidateSandboxExtensions();

    void checkForQualifiedServerTrust(const WebCore::ResourceResponse&);

#if !RELEASE_LOG_DISABLED
    void logCookieInformation() const;
#endif

    void continueWillSendRedirectedRequest(WebCore::ResourceRequest&&, WebCore::ResourceRequest&& redirectRequest, WebCore::ResourceResponse&&, std::optional<WebCore::PCM::AttributionTriggerData>&&, CompletionHandler<void(WebCore::ResourceRequest&&)>&&);
    void didFinishWithRedirectResponse(WebCore::ResourceRequest&&, WebCore::ResourceRequest&& redirectRequest, WebCore::ResourceResponse&&);
    WebCore::ResourceResponse sanitizeResponseIfPossible(WebCore::ResourceResponse&&, WebCore::ResourceResponse::SanitizationType);

    // ContentSecurityPolicyClient
    void addConsoleMessage(MessageSource, MessageLevel, const String&, unsigned long requestIdentifier = 0) final;
    void enqueueSecurityPolicyViolationEvent(WebCore::SecurityPolicyViolationEventInit&&) final;

    // HTTP 103 Early Hints.
    void handleEarlyHintsResponse(WebCore::ResourceResponse&&);
    WebCore::ResourceRequest constructPreconnectRequest(const WebCore::ResourceRequest&, const URL&);
    void startPreconnectTask(const URL& baseURL, const WebCore::LinkHeader&, const WebCore::ContentSecurityPolicy&);
    void startPreconnectTaskAfterContentRuleListCheck(NetworkLoadParameters&&, const URL& mainDocumentURL);
    void startPreconnectTaskIgnoringContentRuleLists(NetworkLoadParameters&&);

    void logSlowCacheRetrieveIfNeeded(const NetworkCache::Cache::RetrieveInfo&);

    std::optional<Seconds> validateCacheEntryForMaxAgeCapValidation(const WebCore::ResourceRequest&, const WebCore::ResourceRequest& redirectRequest, const WebCore::ResourceResponse&);

    enum class IncludeRemoteIPAddress : bool { No, Yes };
    ResourceLoadInfo resourceLoadInfo(const WebCore::ResourceResponse&, IncludeRemoteIPAddress = IncludeRemoteIPAddress::No);
    void sendResourceLoadDidSendRequestIfNeeded(const WebCore::ResourceRequest&);
    void continuePendingNavigationRedirectIfNeeded(const WebCore::ResourceRequest&);
#if ENABLE(WK_WEB_EXTENSIONS)
    String directConnectionIPAddressForWebExtensions(const WebCore::ResourceResponse&) const;
#endif

#if ENABLE(CONTENT_FILTERING)
    void startContentFiltering(WebCore::ResourceRequest&&, CompletionHandler<void(WebCore::ResourceRequest)>&&);
#endif

    // ReportingClient
    void notifyReportObservers(Ref<WebCore::Report>&&) final;
    String endpointURIForToken(const String&) const final;
    void sendReportToEndpoints(const URL& baseURL, std::span<const String> endpointURIs, std::span<const String> endpointTokens, Ref<WebCore::FormData>&& report, WebCore::ViolationReportType) final;
    String httpUserAgent() const final { return originalRequest().httpUserAgent(); }
    void initializeReportingEndpoints(const WebCore::ResourceResponse&);
    NODELETE WebCore::FrameIdentifier frameIdentifierForReport() const;

    enum class IsFromServiceWorker : bool { No, Yes };
    void willSendRedirectedRequestInternal(WebCore::ResourceRequest&&, WebCore::ResourceRequest&& redirectRequest, WebCore::ResourceResponse&&, IsFromServiceWorker, CompletionHandler<void(WebCore::ResourceRequest&&)>&&);
    void continueWillSendRedirectedRequestAfterContentFiltering(WebCore::ResourceRequest&&, WebCore::ResourceRequest&& redirectRequest, WebCore::ResourceResponse&&, IsFromServiceWorker, CompletionHandler<void(WebCore::ResourceRequest&&)>&&);
    void continueWillSendRedirectedRequestAfterLocalNetworkAccessCheck(WebCore::ResourceRequest&&, WebCore::ResourceRequest&& redirectRequest, WebCore::ResourceResponse&&, IsFromServiceWorker, CompletionHandler<void(WebCore::ResourceRequest&&)>&&);
    std::optional<WebCore::NetworkLoadMetrics> computeResponseMetrics(const WebCore::ResourceResponse&) const;

    void startRequest(const WebCore::ResourceRequest&);
    bool abortIfServiceWorkersOnly();

    NODELETE bool shouldSendResourceLoadMessages() const;

    void sendDidReceiveDataMessage(const WebCore::FragmentedSharedBuffer&);

#if ENABLE(CONTENT_EXTENSIONS)
    void updateBytesTransferredOverNetwork(size_t bytesTransferredOverNetwork);
    void reportNetworkUsageToAllSharedWorkerObjects(WebCore::SharedWorkerIdentifier, size_t bytesTransferredOverNetworkDelta);
    void reportNetworkUsageToAllServiceWorkerClients(WebCore::ServiceWorkerIdentifier, size_t bytesTransferredOverNetworkDelta);
#endif

#if ENABLE(BLOCKING_OF_LOCAL_FILE_LOADS_WITHOUT_SANDBOX_EXTENSION)
    bool isLocalFileLoadAllowed(const URL&);
#endif

#if USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)
    void removeQuickLookTemporaryFilesIfNeeded(const String& folder);
    void sendDidFinishQuickLookResourceLoadMessage();
    void writeTemporaryQuickLookData(const WebCore::FragmentedSharedBuffer&);
#endif

    NetworkResourceLoadParameters m_parameters;
    Vector<Ref<SandboxExtension>> m_extensionsToRevoke;

    Ref<NetworkConnectionToWebProcess> m_connection;

    RefPtr<NetworkLoad> m_networkLoad;

    WebCore::ResourceResponse m_response;

    WebCore::SharedBufferBuilder m_bufferedData;
    unsigned m_redirectCount { 0 };

    const std::unique_ptr<SynchronousLoadData> m_synchronousLoadData;
    Vector<Ref<WebCore::BlobDataFileReference>> m_fileReferences;

    const RefPtr<WebCore::PendingStreamState> m_pendingStreamState;

    bool m_wasStarted { false };
    bool m_didConsumeSandboxExtensions { false };
    bool m_isAllowedToAskUserForCredentials { false };
    size_t m_numBytesReceived { 0 };
#if ENABLE(CONTENT_EXTENSIONS)
    size_t m_bytesTransferredOverNetwork { 0 };
#endif

    WebCore::Timer m_bufferingTimer;
    RefPtr<NetworkCache::Cache> m_cache;
    WebCore::SharedBufferBuilder m_bufferedDataForCache;
    std::optional<NetworkCache::CompressionDictionaryEntry::Info> m_compressionDictionaryInfoForCache;
    std::unique_ptr<NetworkCache::Entry> m_cacheEntryForValidation;
    WebCore::ResourceRequest m_requestForCacheEntryValidation;
    std::unique_ptr<NetworkCache::Entry> m_cacheEntryForMaxAgeCapValidation;
    bool m_isWaitingContinueWillSendRequestForCachedRedirect { false };
    std::unique_ptr<NetworkCache::Entry> m_cacheEntryWaitingForContinueDidReceiveResponse;
    const Ref<NetworkLoadChecker> m_networkLoadChecker;
    bool m_shouldRestartLoad { false };
    // Holds the completion handler of the response currently awaiting ContinueDidReceiveResponse from the WebProcess.
    // Multipart/x-mixed-replace can add more than one when the network layer does not serialize the parts itself
    // (see HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)), hence a Deque rather than a single handler: every handler
    // is still answered rather than destroyed. Added by 313118@main.
    Deque<ResponseCompletionHandler> m_responseCompletionHandlers;

#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    // The network layer can deliver follow-up multipart/x-mixed-replace parts (and their data, and the end of the
    // load) before the WebProcess has answered ContinueDidReceiveResponse for the previous part, whose content-policy
    // check is asynchronous. The WebProcess must not see anything past a response it has not validated yet, so while a
    // response is outstanding every message is queued here and replayed in order from continueDidReceiveResponse().
    // See deliverDeferredMessages() / didReceiveResponse().
    struct DeferredResponse {
        WebCore::ResourceResponse response;
        PrivateRelayed privateRelayed;
        ResponseCompletionHandler completionHandler;
    };
    using DeferredMessage = WTF::Variant<DeferredResponse, Ref<const WebCore::FragmentedSharedBuffer>, WebCore::NetworkLoadMetrics, WebCore::ResourceError>;
    Deque<DeferredMessage> m_deferredMessages;
    // Bounds how much data we retain on behalf of a WebProcess that never answers ContinueDidReceiveResponse,
    // so that it cannot grow the network process' memory without limit.
    size_t m_deferredMessagesSize { 0 };
    // Whether a response is being processed, from the moment didReceiveResponse() starts on it until its completion
    // handler runs. Tracked explicitly rather than derived from m_responseCompletionHandlers, because
    // didReceiveResponse() can take asynchronous steps (processClearSiteDataHeader()) before appending the handler,
    // and nothing may be delivered to the WebProcess in that window.
    bool m_isProcessingResponse { false };
#endif

    bool m_shouldCaptureExtraNetworkLoadMetrics { false };
    bool m_isKeptAlive { false };
    bool m_didSendResponse { false };
    bool m_isDone { false };
    bool m_hasReceivedEarlyHints { false };
    bool m_canUseCompressionDictionary { false };

    std::optional<NetworkActivityTracker> m_networkActivityTracker;
    RefPtr<ServiceWorkerFetchTask> m_serviceWorkerFetchTask;
    WeakPtr<WebCore::SWServerRegistration> m_serviceWorkerRegistration;
    std::optional<ServiceWorkerTimingInfo> m_serviceWorkerTimingInfo;

    NetworkResourceLoadIdentifier m_resourceLoadID;
    bool m_didSendRequestMessage { false };
    std::optional<NetworkResourceLoadIdentifier> m_redirectedResourceLoadID;
    URL m_originalURLForResourceLoadInfo;
    String m_originalHTTPMethodForResourceLoadInfo;
    WebCore::ResourceResponse m_redirectResponse;
#if ENABLE(WK_WEB_EXTENSIONS)
    URL m_redirectedURL;
    String m_redirectedHTTPMethod;
#endif
    URL m_firstResponseURL; // First URL in response's URL list (https://fetch.spec.whatwg.org/#concept-response-url-list).
    std::optional<WebCore::CrossOriginOpenerPolicyEnforcementResult> m_currentCoopEnforcementResult;

#if ENABLE(CONTENT_FILTERING)
    RefPtr<WebCore::ContentFilter> m_contentFilter;
    WebCore::ContentFilterUnblockHandler m_unblockHandler;
    String m_unblockRequestDeniedScript;
#endif

    PrivateRelayed m_privateRelayed { PrivateRelayed::No };
    MemoryCompactRobinHoodHashMap<String, String> m_reportingEndpoints;

    std::unique_ptr<WebCore::ResourceResponse> m_redirectionForCurrentNavigation;

#if USE(QUICK_LOOK)
    String m_temporaryQuickLookFilename;
    FileSystem::FileHandle m_temporaryQuickLookFileHandle;
#endif
};

} // namespace WebKit
