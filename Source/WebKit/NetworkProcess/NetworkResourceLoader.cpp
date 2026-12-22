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

#include "config.h"
#include "NetworkResourceLoader.h"

#include "ArgumentCoders.h"
#include "EarlyHintsPreloadCache.h"
#include "EarlyHintsPreloadTask.h"
#include "FormDataReference.h"
#include "LoadedWebArchive.h"
#include "Logging.h"
#include "MessageSenderInlines.h"
#include "NavigationResponseProcessSwap.h"
#include "NetworkCache.h"
#include "NetworkCacheSpeculativeLoadManager.h"
#include "NetworkConnectionToWebProcess.h"
#include "NetworkConnectionToWebProcessMessages.h"
#include "NetworkLoad.h"
#include "NetworkLoadChecker.h"
#include "NetworkLoadParameters.h"
#include "NetworkOriginAccessPatterns.h"
#include "NetworkProcess.h"
#include "NetworkProcessConnectionMessages.h"
#include "NetworkProcessProxyMessages.h"
#include "NetworkSchemeRegistry.h"
#include "NetworkSession.h"
#include "NetworkStorageManager.h"
#include "NetworkStorageSession.h"
#include "PreconnectTask.h"
#include "PrivateRelayed.h"
#include "QualifiedServerTrustFetch.h"
#include "ResourceLoadInfo.h"
#include "ServiceWorkerFetchTask.h"
#include "SharedBufferReference.h"
#include "WebErrors.h"
#include "WebFrameProxyFromNetworkProcessMessages.h"
#include "WebLoaderStrategy.h"
#include "WebPageMessages.h"
#include "WebResourceLoaderMessages.h"
#include "WebSWServerConnection.h"
#include "WebSharedWorkerServer.h"
#include "WebsiteDataStore.h"
#include "WebsiteDataStoreParameters.h"
#include <WebCore/BlobDataFileReference.h>
#include <WebCore/COEPInheritenceViolationReportBody.h>
#include <WebCore/CORPViolationReportBody.h>
#include <WebCore/CacheValidation.h>
#include <WebCore/CertificateInfo.h>
#include <WebCore/ClientOrigin.h>
#include <WebCore/ContentSecurityPolicy.h>
#include <WebCore/CrossOriginEmbedderPolicy.h>
#include <WebCore/DiagnosticLoggingClient.h>
#include <WebCore/DiagnosticLoggingKeys.h>
#include <WebCore/DocumentIsolationPolicy.h>
#include <WebCore/ExceptionOr.h>
#include <WebCore/HTTPParsers.h>
#include <WebCore/HTTPStatusCodes.h>
#include <WebCore/LegacySchemeRegistry.h>
#include <WebCore/LinkHeader.h>
#include <WebCore/LinkRelAttribute.h>
#include <WebCore/LocalNetworkAccess.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/NetworkClientSettings.h>
#include <WebCore/NetworkLoadMetrics.h>
#include <WebCore/OriginAccessPatterns.h>
#include <WebCore/PendingStreamState.h>
#include <WebCore/RFC8941.h>
#include <WebCore/ReferrerPolicy.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/ReportingScope.h>
#include <WebCore/ResourceLoaderOptions.h>
#include <WebCore/SWServer.h>
#include <WebCore/SWServerRegistration.h>
#include <WebCore/SameSiteInfo.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/SecurityPolicy.h>
#include <WebCore/ShareableResource.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/URLPattern.h>
#include <WebCore/URLPatternOptions.h>
#include <WebCore/ViolationReportType.h>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/RunLoop.h>
#include <wtf/text/MakeString.h>

#if ENABLE(CONTENT_EXTENSIONS)
#include "NetworkContentRuleListManager.h"
#include <WebCore/ContentExtensionsBackend.h>
#include <WebCore/ContentRuleListResults.h>
#endif

#if USE(QUICK_LOOK)
#include <WebCore/PreviewConverter.h>
#endif

#if ENABLE(CONTENT_FILTERING)
#include <WebCore/ContentFilter.h>
#include <WebCore/ContentFilterUnblockHandler.h>
#endif

#if PLATFORM(COCOA)
#include "NetworkDataTaskCocoa.h"
#include "PathsBlockedForSandboxExtensions.h"
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#define LOADER_RELEASE_LOG_WITH_THIS(thisPtr, fmt, ...) RELEASE_LOG(Network, "%p - [pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ", isMainResource=%d, destination=%u, isSynchronous=%d] NetworkResourceLoader::" fmt, WTF::getPtr(thisPtr), thisPtr->webPageProxyID().toUInt64(), thisPtr->pageID().toUInt64(), thisPtr->frameID().toUInt64(), thisPtr->coreIdentifier().toUInt64(), thisPtr->isMainResource(), static_cast<unsigned>(thisPtr->m_parameters.options.destination), thisPtr->isSynchronous(), ##__VA_ARGS__)
#define LOADER_RELEASE_LOG(fmt, ...) RELEASE_LOG(Network, "%p - [pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ", isMainResource=%d, destination=%u, isSynchronous=%d] NetworkResourceLoader::" fmt, this, webPageProxyID().toUInt64(), pageID().toUInt64(), frameID().toUInt64(), coreIdentifier().toUInt64(), isMainResource(), static_cast<unsigned>(m_parameters.options.destination), isSynchronous(), ##__VA_ARGS__)
#define LOADER_RELEASE_LOG_DEBUG(fmt, ...) RELEASE_LOG_DEBUG(Network, "%p - [pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ", isMainResource=%d, destination=%u, isSynchronous=%d] NetworkResourceLoader::" fmt, this, webPageProxyID().toUInt64(), pageID().toUInt64(), frameID().toUInt64(), coreIdentifier().toUInt64(), isMainResource(), static_cast<unsigned>(m_parameters.options.destination), isSynchronous(), ##__VA_ARGS__)
#define LOADER_RELEASE_LOG_ERROR(fmt, ...) RELEASE_LOG_ERROR(Network, "%p - [pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ", isMainResource=%d, destination=%u, isSynchronous=%d] NetworkResourceLoader::" fmt, this, webPageProxyID().toUInt64(), pageID().toUInt64(), frameID().toUInt64(), coreIdentifier().toUInt64(), isMainResource(), static_cast<unsigned>(m_parameters.options.destination), isSynchronous(), ##__VA_ARGS__)
#define LOADER_RELEASE_LOG_FAULT(fmt, ...) RELEASE_LOG_FAULT(Network, "%p - [pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", frameID=%" PRIu64 ", resourceID=%" PRIu64 ", isMainResource=%d, destination=%u, isSynchronous=%d] NetworkResourceLoader::" fmt, this, webPageProxyID().toUInt64(), pageID().toUInt64(), frameID().toUInt64(), coreIdentifier().toUInt64(), isMainResource(), static_cast<unsigned>(m_parameters.options.destination), isSynchronous(), ##__VA_ARGS__)

namespace WebKit {
using namespace WebCore;

#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
// Upper bounds on what may accumulate in m_deferredMessages while the WebProcess has not yet answered
// ContinueDidReceiveResponse. Generous for a fast load whose data outruns the content-policy check, but keeps a
// WebProcess that never answers from growing the network process' memory without limit.
static constexpr size_t maximumDeferredMessagesSize = 100 * MB;
static constexpr size_t maximumDeferredMessageCount = 1024;
#endif

struct NetworkResourceLoader::SynchronousLoadData {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(NetworkResourceLoader);

    SynchronousLoadData(CompletionHandler<void(const ResourceError&, const ResourceResponse, Vector<uint8_t>&&)>&& reply)
        : delayedReply(WTF::move(reply))
    {
        ASSERT(delayedReply);
    }
    ResourceRequest currentRequest;
    CompletionHandler<void(const ResourceError&, const ResourceResponse, Vector<uint8_t>&&)> delayedReply;
    ResourceResponse response;
    ResourceError error;
};

static void sendReplyToSynchronousRequest(NetworkResourceLoader::SynchronousLoadData& data, const FragmentedSharedBuffer* buffer, const NetworkLoadMetrics& metrics)
{
    ASSERT(data.delayedReply);
    ASSERT(!data.response.isNull() || !data.error.isNull());

    if (!data.delayedReply)
        return;

    Vector<uint8_t> responseBuffer;
    if (buffer && buffer->size())
        responseBuffer.append(buffer->makeContiguous()->span());

    data.response.setDeprecatedNetworkLoadMetrics(Box<NetworkLoadMetrics>::create(metrics));

    data.delayedReply(data.error, data.response, WTF::move(responseBuffer));
    data.delayedReply = nullptr;
}

NetworkResourceLoader::NetworkResourceLoader(NetworkResourceLoadParameters&& parameters, NetworkConnectionToWebProcess& connection, CompletionHandler<void(const ResourceError&, const ResourceResponse, Vector<uint8_t>&&)>&& synchronousReply)
    : m_parameters { WTF::move(parameters) }
    , m_connection { connection }
    , m_fileReferences(connection.resolveBlobReferences(m_parameters))
    , m_isAllowedToAskUserForCredentials { m_parameters.clientCredentialPolicy == ClientCredentialPolicy::MayAskClientForCredentials }
    , m_bufferingTimer { *this, &NetworkResourceLoader::bufferingTimerFired }
    , m_networkLoadChecker { NetworkLoadChecker::create(this, &connection.schemeRegistry(), FetchOptions { m_parameters.options },
        sessionID(), webPageProxyID(), HTTPHeaderMap { m_parameters.originalRequestHeaders }, URL { m_parameters.request.url() },
        URL { m_parameters.documentURL }, m_parameters.sourceOrigin.copyRef(), m_parameters.topOrigin.copyRef(), m_parameters.parentOrigin(),
        m_parameters.preflightPolicy, originalRequest().httpReferrer(), m_parameters.allowPrivacyProxy, m_parameters.advancedPrivacyProtections,
        connection.captureExtraNetworkLoadMetricsEnabled(), isMainFrameLoad() ? NetworkLoadChecker::LoadType::MainFrame : NetworkLoadChecker::LoadType::Other) }
    , m_shouldCaptureExtraNetworkLoadMetrics(m_connection->captureExtraNetworkLoadMetricsEnabled())
    , m_resourceLoadID { NetworkResourceLoadIdentifier::generate() }
{
    ASSERT(RunLoop::isMain());

    if (CheckedPtr session = NetworkProcess::singleton().networkSession(sessionID()))
        m_cache = session->cache();

    if (m_parameters.cspResponseHeaders)
        m_networkLoadChecker->setCSPResponseHeaders(ContentSecurityPolicyResponseHeaders { m_parameters.cspResponseHeaders.value() });
    m_networkLoadChecker->setParentCrossOriginEmbedderPolicy(m_parameters.parentCrossOriginEmbedderPolicy);
    m_networkLoadChecker->setCrossOriginEmbedderPolicy(m_parameters.crossOriginEmbedderPolicy);
    m_networkLoadChecker->setDocumentIsolationPolicy(m_parameters.documentIsolationPolicy);
#if ENABLE(CONTENT_EXTENSIONS)
    m_networkLoadChecker->setContentExtensionController(URL { m_parameters.mainDocumentURL }, URL { m_parameters.frameURL }, m_parameters.userContentControllerIdentifier);
#endif
    if (synchronousReply)
        lazyInitialize(m_synchronousLoadData, makeUnique<SynchronousLoadData>(WTF::move(synchronousReply)));

    if (RefPtr body = m_parameters.request.httpBody()) {
        if (body->isPendingStream()) {
            lazyInitialize(m_pendingStreamState, PendingStreamState::create());
            body->setPendingStreamState(*m_pendingStreamState);
        }
    }
}

NetworkResourceLoader::~NetworkResourceLoader()
{
    ASSERT(RunLoop::isMain());
    ASSERT(!m_networkLoad);
    ASSERT(!m_serviceWorkerFetchTask);
    ASSERT(!isSynchronous() || !m_synchronousLoadData->delayedReply);
    ASSERT(m_fileReferences.isEmpty());
#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    // Before answering the handlers: answering one runs the wrapper installed by didReceiveResponse(), which would
    // otherwise try to deliver deferred messages from here.
    cancelDeferredMessages();
#endif
    while (!m_responseCompletionHandlers.isEmpty())
        m_responseCompletionHandlers.takeFirst()(PolicyAction::Ignore);
}

bool NetworkResourceLoader::canUseCache(const ResourceRequest& request) const
{
    if (!m_cache)
        return false;
    ASSERT(!sessionID().isEphemeral());

    if (!request.url().protocolIsInHTTPFamily())
        return false;
    if (originalRequest().cachePolicy() == WebCore::ResourceRequestCachePolicy::DoNotUseAnyCache)
        return false;

    return true;
}

bool NetworkResourceLoader::isAllowedToAskUserForCredentials() const
{
    return m_isAllowedToAskUserForCredentials && m_networkLoadChecker->crossOriginEmbedderPolicyAllowsCredentials();
}

bool NetworkResourceLoader::canUseCachedRedirect(const ResourceRequest& request) const
{
    if (!canUseCache(request) || m_cacheEntryForMaxAgeCapValidation)
        return false;
    // Limit cached redirects to avoid cycles and other trouble.
    // Networking layer follows over 30 redirects but caching that many seems unnecessary.
    static const unsigned maximumCachedRedirectCount { 5 };
    if (m_redirectCount > maximumCachedRedirectCount)
        return false;

    return true;
}

StoredCredentialsPolicy NetworkResourceLoader::storedCredentialsPolicy() const
{
    if (m_parameters.storedCredentialsPolicy == StoredCredentialsPolicy::Use)
        return m_networkLoadChecker->storedCredentialsPolicy();
    return m_parameters.storedCredentialsPolicy;
}

bool NetworkResourceLoader::isSynchronous() const
{
    return !!m_synchronousLoadData;
}

void NetworkResourceLoader::start()
{
    // A new main-frame navigation supersedes any early hints preloads still parked for this frame.
    if (isMainFrameLoad()) {
        if (CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID()))
            session->earlyHintsPreloadCache()->clear(globalFrameID());
    }
    startRequest(originalRequest());
}

void NetworkResourceLoader::startRequest(const ResourceRequest& newRequest)
{
    ASSERT(RunLoop::isMain());
    LOADER_RELEASE_LOG("startRequest");

    m_networkActivityTracker = protect(connectionToWebProcess())->startTrackingResourceLoad(pageID(), coreIdentifier(), isMainFrameLoad());

    ASSERT(!m_wasStarted);
    m_wasStarted = true;

    m_networkLoadChecker->check(ResourceRequest { newRequest }, this, [weakThis = WeakPtr { *this }](auto&& result) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;

        WTF::switchOn(result,
            [protectedThis](ResourceError& error) {
                LOADER_RELEASE_LOG_WITH_THIS(protectedThis, "start: NetworkLoadChecker::check returned an error (error.domain=%" PUBLIC_LOG_STRING ", error.code=%d, isCancellation=%d)", error.domain(), error.errorCode(), error.isCancellation());
                if (!error.isCancellation())
                    protectedThis->didFailLoading(error);
            },
            [protectedThis](NetworkLoadChecker::RedirectionTriplet& triplet) {
                LOADER_RELEASE_LOG_WITH_THIS(protectedThis, "start: NetworkLoadChecker::check returned a synthetic redirect");
                protectedThis->m_isWaitingContinueWillSendRequestForCachedRedirect = true;
                protectedThis->willSendRedirectedRequest(WTF::move(triplet.request), WTF::move(triplet.redirectRequest), WTF::move(triplet.redirectResponse), [](auto) { });
            },
            [protectedThis](ResourceRequest& request) {
                LOADER_RELEASE_LOG_WITH_THIS(protectedThis, "start: NetworkLoadChecker::check is done");
                Function<void()> proceedWithLoad = [protectedThis, request = ResourceRequest { request }] mutable {
                    if (protectedThis->canUseCache(request)) {
                        protectedThis->retrieveCacheEntry(request);
                        return;
                    }

                    protectedThis->startNetworkLoad(WTF::move(request), FirstLoad::Yes);
                };
                if (protectedThis->retrieveEarlyHintsPreload(request, proceedWithLoad))
                    return;

                proceedWithLoad();
            }
        );
    });
}

#if ENABLE(CONTENT_FILTERING)

void NetworkResourceLoader::startContentFiltering(ResourceRequest&& request, CompletionHandler<void(ResourceRequest)>&& completionHandler)
{
    if (!isMainResource()) {
        completionHandler(WTF::move(request));
        return;
    }
    m_contentFilter = ContentFilter::create(*this, isMainFrameLoad() ? IsMainFrameLoad::Yes : IsMainFrameLoad::No);
    RefPtr contentFilter = m_contentFilter;
#if HAVE(AUDIT_TOKEN)
    contentFilter->setHostProcessAuditToken(protect(NetworkProcess::singleton())->sourceApplicationAuditToken());
#endif
    contentFilter->startFilteringMainResource(request.url());

    CompletionHandler<void(ResourceRequest)> completion = [contentFilter, completionHandler = WTF::move(completionHandler)](ResourceRequest&& request) mutable {
        ASSERT(isMainRunLoop());
        if (contentFilter && request.isNull())
            contentFilter->stopFilteringMainResource();
        completionHandler(WTF::move(request));
    };
    contentFilter->continueAfterWillSendRequest(WTF::move(request), ResourceResponse(), WTF::move(completion));
}

#endif

static bool hasUnsupportedRequestHeadersForEarlyHintsPreload(const HTTPHeaderMap& headers)
{
    // Early Hints preloads only send default headers; avoid serving them to requests carrying extra headers.
    if (!headers.uncommonHeaders().isEmpty())
        return true;

    for (const auto& header : headers.commonHeaders()) {
        switch (header.key) {
        case HTTPHeaderName::Accept:
        case HTTPHeaderName::AcceptEncoding:
        case HTTPHeaderName::AcceptLanguage:
        case HTTPHeaderName::AvailableDictionary:
        case HTTPHeaderName::Cookie:
        case HTTPHeaderName::DNT:
        case HTTPHeaderName::DictionaryID:
        case HTTPHeaderName::Origin:
        case HTTPHeaderName::Referer:
        case HTTPHeaderName::SecFetchDest:
        case HTTPHeaderName::SecFetchMode:
        case HTTPHeaderName::SecFetchSite:
        case HTTPHeaderName::SecGPC:
        case HTTPHeaderName::SecPurpose:
        case HTTPHeaderName::UpgradeInsecureRequests:
        case HTTPHeaderName::UserAgent:
            continue;
        default:
            return true;
        }
    }
    return false;
}

bool NetworkResourceLoader::canUseEarlyHintsPreload(const ResourceRequest& request) const
{
    if (request.httpMethod() != "GET"_s)
        return false;

    if (request.isConditional())
        return false;

    switch (originalRequest().cachePolicy()) {
    case WebCore::ResourceRequestCachePolicy::DoNotUseAnyCache:
    case WebCore::ResourceRequestCachePolicy::ReloadIgnoringCacheData:
    case WebCore::ResourceRequestCachePolicy::RefreshAnyCacheData:
        return false;
    case WebCore::ResourceRequestCachePolicy::UseProtocolCachePolicy:
    case WebCore::ResourceRequestCachePolicy::ReturnCacheDataElseLoad:
    case WebCore::ResourceRequestCachePolicy::ReturnCacheDataDontLoad:
        break;
    }

    if (hasUnsupportedRequestHeadersForEarlyHintsPreload(request.httpHeaderFields()))
        return false;

    return true;
}

bool NetworkResourceLoader::retrieveEarlyHintsPreload(const ResourceRequest& request, Function<void()>& proceedWithLoad)
{
    if (!canUseEarlyHintsPreload(request))
        return false;

    CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID());
    if (!session)
        return false;

    auto effectiveStoredCredentialsPolicy = storedCredentialsPolicy();
    CheckedPtr storageSession = protect(NetworkProcess::singleton())->storageSession(sessionID());
    auto entry = session->earlyHintsPreloadCache()->take(globalFrameID(), request, m_parameters.options.mode, effectiveStoredCredentialsPolicy, storageSession.get());
    if (!entry) {
        // The preload may still be in flight. Attach to it rather than starting a second identical
        // load; when it settles we retry, and fall through to a normal load if it is unusable. Only
        // take the continuation once we know a preload is worth waiting for, since the caller still
        // needs it otherwise.
        if (!session->earlyHintsPreloadCache()->hasMatchingInFlightPreload(globalFrameID(), request, m_parameters.options.mode, effectiveStoredCredentialsPolicy))
            return false;

        session->earlyHintsPreloadCache()->addInFlightPreloadWaiter(globalFrameID(), request.cachePartition(), request.url(), m_parameters.options.mode, effectiveStoredCredentialsPolicy, [weakThis = WeakPtr { *this }, request = ResourceRequest { request }, proceedWithLoad = WTF::move(proceedWithLoad)] mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;
            Function<void()> noFurtherWait;
            if (!protectedThis->retrieveEarlyHintsPreload(request, noFurtherWait))
                proceedWithLoad();
        });
        return true;
    }

    LOADER_RELEASE_LOG("retrieveEarlyHintsPreload: retrieved an entry from the early hints preload cache");
    m_servedFromEarlyHintsPreload = true;
    // The preload already seeded the network cache, so this entry only carries the response to the
    // consumer and is never stored. Building it here rather than via NetworkCache::Cache lets an
    // ephemeral session, which has no cache at all, still consume its preloads. The key is never used.
    NetworkCache::Key key { request.cachePartition(), "Resource"_s, request.httpHeaderField(HTTPHeaderName::Range), request.url().stringWithoutFragmentIdentifier(), { } };
    auto cacheEntry = makeUnique<NetworkCache::Entry>(key, entry->response, entry->privateRelayed, entry->releaseBuffer(), entry->varyingRequestHeaders);
    retrieveCacheEntryInternal(WTF::move(cacheEntry), ResourceRequest { request });
    return true;
}

void NetworkResourceLoader::retrieveCacheEntry(const ResourceRequest& request)
{
    LOADER_RELEASE_LOG("retrieveCacheEntry: isMainFrameLoad=%d", isMainFrameLoad());
    ASSERT(canUseCache(request));

    Ref protectedThis { *this };
    RefPtr cache = m_cache;
    if (isMainFrameLoad()) {
        ASSERT(m_parameters.options.mode == FetchOptions::Mode::Navigate);
        if (CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID())) {
            if (auto entry = session->prefetchCache().take(request.url())) {
                LOADER_RELEASE_LOG("retrieveCacheEntry: retrieved an entry from the prefetch cache (isRedirect=%d)", !entry->redirectRequest.isNull());
                if (!entry->redirectRequest.isNull()) {
                    auto cacheEntry = cache->makeRedirectEntry(request, storedCredentialsPolicy(), entry->response, entry->redirectRequest);
                    retrieveCacheEntryInternal(WTF::move(cacheEntry), ResourceRequest { request });
                    auto maxAgeCap = validateCacheEntryForMaxAgeCapValidation(request, entry->redirectRequest, entry->response);
                    cache->storeRedirect(request, storedCredentialsPolicy(), entry->response, entry->redirectRequest, maxAgeCap);
                    return;
                }
                auto buffer = entry->releaseBuffer();
                auto cacheEntry = cache->makeEntry(request, storedCredentialsPolicy(), entry->response, entry->privateRelayed, buffer.copyRef());
                retrieveCacheEntryInternal(WTF::move(cacheEntry), ResourceRequest { request });
                cache->store(request, storedCredentialsPolicy(), entry->response, entry->privateRelayed, WTF::move(buffer));
                return;
            }
        }
    }

    LOADER_RELEASE_LOG("retrieveCacheEntry: Checking the HTTP disk cache");
    cache->retrieve(request, storedCredentialsPolicy(), globalFrameID(), m_parameters.isNavigatingToAppBoundDomain, m_parameters.allowPrivacyProxy, m_parameters.advancedPrivacyProtections, [weakThis = WeakPtr { *this }, request = ResourceRequest { request }](auto entry, auto info) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        LOADER_RELEASE_LOG_WITH_THIS(protectedThis, "retrieveCacheEntry: Done checking the HTTP disk cache (foundCachedEntry=%d)", !!entry);
        protectedThis->logSlowCacheRetrieveIfNeeded(info);

        if (!entry) {
            protectedThis->startNetworkLoad(WTF::move(request), FirstLoad::Yes);
            return;
        }
        protectedThis->retrieveCacheEntryInternal(WTF::move(entry), WTF::move(request));
    });
}

void NetworkResourceLoader::retrieveCacheEntryInternal(std::unique_ptr<NetworkCache::Entry>&& entry, WebCore::ResourceRequest&& request)
{
    LOADER_RELEASE_LOG("retrieveCacheEntryInternal:");
    if (entry->hasReachedPrevalentResourceAgeCap()) {
        LOADER_RELEASE_LOG("retrieveCacheEntryInternal: Revalidating cached entry because it reached the prevalent resource age cap");
        m_cacheEntryForMaxAgeCapValidation = WTF::move(entry);
        ResourceRequest revalidationRequest = originalRequest();
        startNetworkLoad(WTF::move(revalidationRequest), FirstLoad::Yes);
        return;
    }
    if (entry->redirectRequest()) {
        LOADER_RELEASE_LOG("retrieveCacheEntryInternal: Cached entry is a redirect");
        dispatchWillSendRequestForCacheEntry(WTF::move(request), WTF::move(entry));
        return;
    }
    if (m_parameters.needsCertificateInfo && !entry->response().certificateInfo()) {
        LOADER_RELEASE_LOG("retrieveCacheEntryInternal: Cached entry is missing certificate information so we are not using it");
        startNetworkLoad(WTF::move(request), FirstLoad::Yes);
        return;
    }
    if (entry->needsValidation() || request.cachePolicy() == WebCore::ResourceRequestCachePolicy::RefreshAnyCacheData) {
        LOADER_RELEASE_LOG("retrieveCacheEntryInternal: Cached entry needs revalidation");
        validateCacheEntry(WTF::move(request), WTF::move(entry));
        return;
    }
    LOADER_RELEASE_LOG("retrieveCacheEntryInternal: Cached entry is directly usable");
    didRetrieveCacheEntry(WTF::move(entry));
}

bool NetworkResourceLoader::shouldSendResourceLoadMessages() const
{
    if (m_parameters.pageHasResourceLoadClient)
        return true;

#if ENABLE(WK_WEB_EXTENSIONS)
    if (m_parameters.pageHasLoadedWebExtensions)
        return true;
#endif

    return false;
}

#if ENABLE(BLOCKING_OF_LOCAL_FILE_LOADS_WITHOUT_SANDBOX_EXTENSION)
bool NetworkResourceLoader::isLocalFileLoadAllowed(const URL& url)
{
    bool pathIsAllowed = !pathIsBlockedForSandboxExtensions(url.fileSystemPath());
    LOADER_RELEASE_LOG("isLocalFileLoadAllowed: allowed = %d, path = %{public}s", pathIsAllowed, url.fileSystemPath());
    return pathIsAllowed;
}
#endif // ENABLE(BLOCKING_OF_LOCAL_FILE_LOADS_WITHOUT_SANDBOX_EXTENSION)

void NetworkResourceLoader::startNetworkLoad(ResourceRequest&& request, FirstLoad load)
{
    if (request.url().protocolIsFile() && !m_parameters.resourceSandboxExtension) {
        // Record when a file-load sandbox extension failed to reach the Networking process.
        LOADER_RELEASE_LOG_ERROR("startNetworkLoad: local file load, resourceSandboxExtension not provided");
    }
#if ENABLE(BLOCKING_OF_LOCAL_FILE_LOADS_WITHOUT_SANDBOX_EXTENSION)
        if (request.url().protocolIsFile() && !isLocalFileLoadAllowed(request.url())) {
            LOADER_RELEASE_LOG("startNetworkLoad: stop local file load because a sandbox extension is not provided");
            didFailLoading(internalError(request.url()));
            return;
        }
#endif // ENABLE(BLOCKING_OF_LOCAL_FILE_LOADS_WITHOUT_SANDBOX_EXTENSION)

    if (load == FirstLoad::Yes) {
        consumeSandboxExtensions();

        if (isSynchronous() || m_parameters.maximumBufferingTime > 0_s)
            m_bufferedData.empty();

        if (canUseCache(request)) {
            m_bufferedDataForCache.empty();
            m_compressionDictionaryInfoForCache.reset();
        }
    }

    NetworkLoadParameters parameters = m_parameters.networkLoadParameters();
    parameters.networkActivityTracker = m_networkActivityTracker;
    // NetworkLoadChecker::check() normally turns cookies off, but it doesn't run when
    // serviceWorkerDidNotHandle() restarts a load because its service worker didn't respond.
    // FIXME: Restart those loads through NetworkLoadChecker::check() instead, so that their
    // credentials are handled as for any other load.
    m_networkLoadChecker->applyCredentialsPolicy(request, parameters.storedCredentialsPolicy);

    parameters.siteIsolationEnabled = connectionToWebProcess().sharedPreferencesForWebProcess()->siteIsolationEnabled;

    CheckedPtr networkSession = protect(connectionToWebProcess())->networkSession();
    if (!networkSession) {
        WTFLogAlways("Attempted to create a NetworkLoad with a session (id=%" PRIu64 ") that does not exist.", sessionID().toUInt64());
        LOADER_RELEASE_LOG_ERROR("startNetworkLoad: Attempted to create a NetworkLoad for a session that does not exist (sessionID=%" PRIu64 ")", sessionID().toUInt64());
        protect(NetworkProcess::singleton())->logDiagnosticMessage(webPageProxyID(), WebCore::DiagnosticLoggingKeys::internalErrorKey(), WebCore::DiagnosticLoggingKeys::invalidSessionIDKey(), WebCore::ShouldSample::No);
        didFailLoading(internalError(request.url()));
        return;
    }

    if (request.wasSchemeOptimisticallyUpgraded()) {
        double optimisticUpgradeTimeout { 3 };
        if (double average = networkSession->currentHTTPSConnectionAverageTiming())
            optimisticUpgradeTimeout = average;
        request.setTimeoutInterval(optimisticUpgradeTimeout);
    }

    LOADER_RELEASE_LOG("startNetworkLoad: (isFirstLoad=%d, timeout=%f)", load == FirstLoad::Yes, request.timeoutInterval());

    if (request.url().protocolIsBlob()) {
        ASSERT(parameters.topOrigin);
        parameters.blobFileReferences = networkSession->blobRegistry().filesInBlob(originalRequest().url(), parameters.topOrigin ? std::optional { parameters.topOrigin->data() } : std::nullopt);
    }

    m_canUseCompressionDictionary = shouldFetchWithCompressionDictionary(request);
    if (m_canUseCompressionDictionary) {
        auto destination = m_parameters.options.destination;
        parameters.compressionDictionary = CompressionDictionaryParameters { destination, { }, m_parameters.options.mode == FetchOptions::Mode::NoCors };

        // https://fetch.spec.whatwg.org/#http-network-compression-dictionary-fetch
        // To be added with https://github.com/whatwg/fetch/pull/1854
        // 8. Let bestMatch be the result of finding the best matching dictionary in
        //    compressionDictionaryCache for request.
        // 9. If bestMatch is null, then return the result of running fallback.
        // 10-12. Available-Dictionary, Dictionary-ID and the Accept-Encoding update are left to
        //        the network layer, which has to redo this for a redirect anyway.
        if (auto match = protect(m_cache)->bestCompressionDictionaryMatch(request, destination))
            parameters.compressionDictionary->match = CompressionDictionaryParameters::Match { match->key, match->hash, match->id };
    }

    continueStartNetworkLoad(WTF::move(request), WTF::move(parameters));
}

// https://fetch.spec.whatwg.org/#http-network-compression-dictionary-fetch
// To be added with https://github.com/whatwg/fetch/pull/1854
bool NetworkResourceLoader::shouldFetchWithCompressionDictionary(const ResourceRequest& request) const
{
    if (!protect(connectionToWebProcess())->compressionDictionaryEnabled() || !canUseCache(request))
        return false;

    // 3. If request's mode is "no-cors", then return the result of running fallback.
    // Same-origin is allowed through: what this step guards against is an opaque response, and the
    // WPT tests require a no-cors subresource of its own origin to be served a dictionary.
    if (m_parameters.options.mode == FetchOptions::Mode::NoCors && !m_networkLoadChecker->isSameOriginRequest())
        return false;

    // 4. If the user agent is configured to block cookies for request, then return the result of
    //    running fallback.
    CheckedPtr networkStorageSession = NetworkProcess::singleton().storageSession(sessionID());
    if (!networkStorageSession || networkStorageSession->shouldBlockCookies(originalRequest().firstPartyForCookies(), request.url(), frameID(), webPageProxyID(), ShouldRelaxThirdPartyCookieBlocking::No, IsKnownCrossSiteTracker::No))
        return false;

    // 5. If request's client is not a secure context, then return the result of running fallback.
    return request.url().protocolIs("https"_s);
}

void NetworkResourceLoader::continueStartNetworkLoad(ResourceRequest&& request, NetworkLoadParameters&& parameters)
{
    CheckedPtr networkSession = protect(connectionToWebProcess())->networkSession();
    if (!networkSession) {
        didFailLoading(internalError(request.url()));
        return;
    }

    if (shouldSendResourceLoadMessages()) {
        std::optional<IPC::FormDataReference> httpBody;
        if (RefPtr formData = request.httpBody()) {
            static constexpr auto maxSerializedRequestSize = 1024 * 1024;
            if (formData->lengthInBytes() <= maxSerializedRequestSize)
                httpBody = IPC::FormDataReference { WTF::move(formData) };
        }
        protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::NetworkProcessProxy::ResourceLoadDidSendRequest(webPageProxyID(), resourceLoadInfo(), request, httpBody), 0);
    }

    if (networkSession->shouldSendPrivateTokenIPCForTesting())
        protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::NetworkProcessProxy::DidAllowPrivateTokenUsageByThirdPartyForTesting(sessionID(), request.isPrivateTokenUsageByThirdPartyAllowed(), request.url()), 0);

    if (m_parameters.globalPrivacyControlEnabled) {
        auto requestOrigin = SecurityOrigin::create(request.url());
        if (requestOrigin->isPotentiallyTrustworthy())
            request.addHTTPHeaderFieldIfNotPresent(HTTPHeaderName::SecGPC, "1"_s);
    }

    parameters.request = WTF::move(request);
    parameters.isNavigatingToAppBoundDomain = m_parameters.isNavigatingToAppBoundDomain;
    m_networkLoad = NetworkLoad::create(*this, WTF::move(parameters), *networkSession);
    
    WeakPtr weakThis { *this };
    RefPtr networkLoad = m_networkLoad;
    if (isSynchronous())
        networkLoad->start(); // May delete this object
    else
        networkLoad->startWithScheduling();

    if (weakThis && networkLoad)
        LOADER_RELEASE_LOG("startNetworkLoad: Going to the network (description=%" PUBLIC_LOG_STRING ")", networkLoad->description());
}

ResourceLoadInfo NetworkResourceLoader::resourceLoadInfo()
{
    auto loadedFromCache = [] (const ResourceResponse& response) {
        switch (response.source()) {
        case ResourceResponse::Source::DiskCache:
        case ResourceResponse::Source::DiskCacheAfterValidation:
        case ResourceResponse::Source::MemoryCache:
        case ResourceResponse::Source::MemoryCacheAfterValidation:
        case ResourceResponse::Source::LegacyApplicationCachePlaceholder:
        case ResourceResponse::Source::DOMCache:
            return true;
        case ResourceResponse::Source::Unknown:
        case ResourceResponse::Source::Network:
        case ResourceResponse::Source::ServiceWorker:
        case ResourceResponse::Source::InspectorOverride:
            break;
        }
        return false;
    };

    auto resourceType = [] (WebCore::ResourceRequestRequester requester, WebCore::FetchOptions::Destination destination) {
        switch (requester) {
        case WebCore::ResourceRequestRequester::XHR:
            return ResourceLoadInfo::Type::XMLHTTPRequest;
        case WebCore::ResourceRequestRequester::Fetch:
            return ResourceLoadInfo::Type::Fetch;
        case WebCore::ResourceRequestRequester::Ping:
            return ResourceLoadInfo::Type::Ping;
        case WebCore::ResourceRequestRequester::Beacon:
            return ResourceLoadInfo::Type::Beacon;
        default:
            break;
        }

        switch (destination) {
        case WebCore::FetchOptions::Destination::EmptyString:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Audio:
            return ResourceLoadInfo::Type::Media;
        case WebCore::FetchOptions::Destination::Audioworklet:
        case WebCore::FetchOptions::Destination::CompressionDictionary:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Document:
        case WebCore::FetchOptions::Destination::Iframe:
            return ResourceLoadInfo::Type::Document;
        case WebCore::FetchOptions::Destination::Json:
            return ResourceLoadInfo::Type::Script;
        case WebCore::FetchOptions::Destination::Text:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Embed:
            return ResourceLoadInfo::Type::Object;
        case WebCore::FetchOptions::Destination::Environmentmap:
            return ResourceLoadInfo::Type::Media;
        case WebCore::FetchOptions::Destination::Font:
            return ResourceLoadInfo::Type::Font;
        case WebCore::FetchOptions::Destination::Image:
            return ResourceLoadInfo::Type::Image;
        case WebCore::FetchOptions::Destination::Manifest:
            return ResourceLoadInfo::Type::ApplicationManifest;
        case WebCore::FetchOptions::Destination::Model:
            return ResourceLoadInfo::Type::Media;
        case WebCore::FetchOptions::Destination::Object:
            return ResourceLoadInfo::Type::Object;
        case WebCore::FetchOptions::Destination::Paintworklet:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Report:
            return ResourceLoadInfo::Type::CSPReport;
        case WebCore::FetchOptions::Destination::Script:
            return ResourceLoadInfo::Type::Script;
        case WebCore::FetchOptions::Destination::Serviceworker:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Sharedworker:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Speculationrules:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Style:
            return ResourceLoadInfo::Type::Stylesheet;
        case WebCore::FetchOptions::Destination::Track:
            return ResourceLoadInfo::Type::Media;
        case WebCore::FetchOptions::Destination::Video:
            return ResourceLoadInfo::Type::Media;
        case WebCore::FetchOptions::Destination::Worker:
            return ResourceLoadInfo::Type::Other;
        case WebCore::FetchOptions::Destination::Xslt:
            return ResourceLoadInfo::Type::XSLT;
        }

        ASSERT_NOT_REACHED();
        return ResourceLoadInfo::Type::Other;
    };

    return {
        m_resourceLoadID,
        m_parameters.webFrameID,
        m_parameters.parentFrameID,
        m_parameters.options.resultingClientIdentifier ?: m_parameters.options.clientIdentifier,
        originalRequest().url(),
        originalRequest().httpMethod(),
        WallTime::now(),
        loadedFromCache(m_response),
        resourceType(originalRequest().requester(), m_parameters.options.destination)
    };
}

#if ENABLE(WK_WEB_EXTENSIONS)
String NetworkResourceLoader::directConnectionIPAddressForWebExtensions(const ResourceResponse& response) const
{
    if (!m_parameters.pageHasLoadedWebExtensions || m_serviceWorkerFetchTask || m_privateRelayed == PrivateRelayed::Yes)
        return { };
    // A connection can fail before the server sends a response.
    if (!response.isNull() && response.source() != ResourceResponse::Source::Network)
        return { };
    if (RefPtr networkLoad = m_networkLoad)
        return networkLoad->directConnectionIPAddress();
    return { };
}
#endif

void NetworkResourceLoader::cleanup(LoadResult result)
{
    RELEASE_ASSERT(RunLoop::isMain());
    LOADER_RELEASE_LOG("cleanup: (result=%u)", static_cast<unsigned>(result));

    m_isDone = true;

    NetworkActivityTracker::CompletionCode code { };
    switch (result) {
    case LoadResult::Unknown:
        code = NetworkActivityTracker::CompletionCode::Undefined;
        break;
    case LoadResult::Success:
        code = NetworkActivityTracker::CompletionCode::Success;
        break;
    case LoadResult::Failure:
        code = NetworkActivityTracker::CompletionCode::Failure;
        break;
    case LoadResult::Cancel:
        code = NetworkActivityTracker::CompletionCode::Cancel;
        break;
    }

    Ref connection = m_connection;
    connection->stopTrackingResourceLoad(coreIdentifier(), code);

    m_bufferingTimer.stop();

    invalidateSandboxExtensions();

    if (RefPtr networkLoad = std::exchange(m_networkLoad, nullptr))
        networkLoad->clearClient();

    if (RefPtr task = std::exchange(m_serviceWorkerFetchTask, { }))
        task->cancelFromClient();

    // This will cause NetworkResourceLoader to be destroyed and therefore we do it last.
    connection->didCleanupResourceLoader(*this);
}

void NetworkResourceLoader::convertToDownload(DownloadID downloadID, const ResourceRequest& request, const ResourceResponse& response)
{
    LOADER_RELEASE_LOG("convertToDownload: (downloadID=%" PRIu64 ", hasNetworkLoad=%d, pendingResponseCompletionHandlers=%zu)", downloadID.toUInt64(), !!m_networkLoad, m_responseCompletionHandlers.size());

    if (auto resultingClientIdentifier = m_parameters.options.resultingClientIdentifier)
        protect(connectionToWebProcess())->removePendingClientSettings(*resultingClientIdentifier);

    if (RefPtr task = std::exchange(m_serviceWorkerFetchTask, { })) {
        if (task->convertToDownload(protect(protect(NetworkProcess::singleton())->downloadManager()), downloadID, request, response))
            return;
        task->cancelFromClient();
    }

    // This can happen if the resource came from the disk cache.
    if (!m_networkLoad) {
        protect(protect(NetworkProcess::singleton())->downloadManager())->startDownload(sessionID(), downloadID, request, m_parameters.topOrigin ? std::optional { m_parameters.topOrigin->data() } : std::nullopt, m_parameters.isNavigatingToAppBoundDomain, m_parameters.advancedPrivacyProtections);
        abort();
        return;
    }

    auto networkLoad = std::exchange(m_networkLoad, nullptr);

    if (!m_responseCompletionHandlers.isEmpty()) {
        auto firstHandler = m_responseCompletionHandlers.takeFirst();
#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
        cancelDeferredMessages();
#endif
        while (!m_responseCompletionHandlers.isEmpty())
            m_responseCompletionHandlers.takeFirst()(PolicyAction::Ignore);
        protect(protect(NetworkProcess::singleton())->downloadManager())->convertNetworkLoadToDownload(downloadID, networkLoad.releaseNonNull(), WTF::move(firstHandler), WTF::move(m_fileReferences), request, response);
    }
}

void NetworkResourceLoader::abort()
{
    LOADER_RELEASE_LOG("abort: (hasNetworkLoad=%d)", !!m_networkLoad);
    ASSERT(RunLoop::isMain());

    if (m_parameters.options.keepAlive && m_response.isNull() && !m_isKeptAlive) {
        m_isKeptAlive = true;
        LOADER_RELEASE_LOG("abort: Keeping network load alive due to keepalive option");
        protect(connectionToWebProcess())->transferKeptAliveLoad(*this);
        return;
    }

    if (RefPtr task = std::exchange(m_serviceWorkerFetchTask, { })) {
        LOADER_RELEASE_LOG("abort: Cancelling pending service worker fetch task (fetchIdentifier=%" PRIu64 ")", task->fetchIdentifier().toUInt64());
        task->cancelFromClient();
    }

    if (RefPtr networkLoad = m_networkLoad) {
        if (canUseCache(networkLoad->currentRequest())) {
            // We might already have used data from this incomplete load. Ensure older versions don't remain in the cache after cancel.
            if (!m_response.isNull())
                protect(m_cache)->remove(networkLoad->currentRequest(), storedCredentialsPolicy());
        }
        LOADER_RELEASE_LOG("abort: Cancelling network load");
        networkLoad->cancel();
    }

    if (isSynchronous()) {
        m_synchronousLoadData->error = ResourceError { ResourceError::Type::Cancellation };
        sendReplyToSynchronousRequest(*m_synchronousLoadData, nullptr, { });
    }

    cleanup(LoadResult::Cancel);
}

std::optional<NetworkLoadMetrics> NetworkResourceLoader::computeResponseMetrics(const ResourceResponse& response) const
{
    if (parameters().options.mode != FetchOptions::Mode::Navigate)
        return { };

    NetworkLoadMetrics networkLoadMetrics;
    if (auto* metrics = response.deprecatedNetworkLoadMetricsOrNull())
        networkLoadMetrics = *metrics;
    networkLoadMetrics.redirectCount = m_redirectCount;

    return networkLoadMetrics;
}

void NetworkResourceLoader::transferToNewWebProcess(NetworkConnectionToWebProcess& newConnection, const NetworkResourceLoadParameters& parameters)
{
    if (auto resultingClientIdentifier = m_parameters.options.resultingClientIdentifier)
        protect(connectionToWebProcess())->removePendingClientSettings(*resultingClientIdentifier);
    m_connection = newConnection;
    m_parameters.identifier = parameters.identifier;
    m_parameters.webPageProxyID = parameters.webPageProxyID;
    m_parameters.webPageID = parameters.webPageID;
    m_parameters.webFrameID = parameters.webFrameID;
    m_parameters.options.clientIdentifier = parameters.options.clientIdentifier;
    recordLocalNetworkAccessFrame(newConnection, m_response);
    addPendingClientSettings(newConnection, m_response);

    if (parameters.options.resultingClientIdentifier && m_parameters.options.resultingClientIdentifier)
        send(Messages::WebResourceLoader::UpdateResultingClientIdentifier { *parameters.options.resultingClientIdentifier, *m_parameters.options.resultingClientIdentifier });

    ASSERT(!m_responseCompletionHandlers.isEmpty() || m_cacheEntryWaitingForContinueDidReceiveResponse || m_serviceWorkerFetchTask);
    if (RefPtr serviceWorkerRegistration = m_serviceWorkerRegistration.get()) {
        if (RefPtr swConnection = newConnection.swConnection())
            swConnection->transferServiceWorkerLoadToNewWebProcess(*this, *serviceWorkerRegistration, parameters.request);
    }
    if (m_serviceWorkerTimingInfo)
        send(Messages::WebResourceLoader::SetServiceWorkerTimingInfo { *m_serviceWorkerTimingInfo }, coreIdentifier());
    bool willWaitForContinueDidReceiveResponse = true;
    send(Messages::WebResourceLoader::DidReceiveResponse { m_response, m_privateRelayed, willWaitForContinueDidReceiveResponse, computeResponseMetrics(m_response) });
}

bool NetworkResourceLoader::shouldInterruptLoadForXFrameOptions(const String& xFrameOptions, const URL& url)
{
    if (isMainFrameLoad())
        return false;

    switch (parseXFrameOptionsHeader(xFrameOptions)) {
    case XFrameOptionsDisposition::None:
    case XFrameOptionsDisposition::AllowAll:
        return false;
    case XFrameOptionsDisposition::Deny:
        return true;
    case XFrameOptionsDisposition::SameOrigin: {
        auto origin = SecurityOrigin::create(url);
        auto topFrameOrigin = m_parameters.frameAncestorOrigins.last();
        if (!origin->isSameSchemeHostPort(topFrameOrigin))
            return true;
        for (Ref ancestorOrigin : borrow(m_parameters.frameAncestorOrigins)) {
            if (!origin->isSameSchemeHostPort(ancestorOrigin))
                return true;
        }
        return false;
    }
    case XFrameOptionsDisposition::Conflict: {
        auto errorMessage = makeString("Multiple 'X-Frame-Options' headers with conflicting values ('"_s, xFrameOptions, "') encountered when loading '"_s, url.stringCenterEllipsizedToLength(), "'. Falling back to 'DENY'."_s);
        send(Messages::WebPage::AddConsoleMessage { frameID(), MessageSource::Security, MessageLevel::Error, errorMessage, coreIdentifier() }, pageID());
        return true;
    }
    case XFrameOptionsDisposition::Invalid: {
        auto errorMessage = makeString("Invalid 'X-Frame-Options' header encountered when loading '"_s, url.stringCenterEllipsizedToLength(), "': '"_s, xFrameOptions, "' is not a recognized directive. The header will be ignored."_s);
        send(Messages::WebPage::AddConsoleMessage { frameID(), MessageSource::Security, MessageLevel::Error, errorMessage, coreIdentifier() }, pageID());
        return false;
    }
    }
    ASSERT_NOT_REACHED();
    return false;
}

bool NetworkResourceLoader::shouldInterruptLoadForCSPFrameAncestorsOrXFrameOptions(const ResourceResponse& response)
{
    ASSERT(isMainResource());

    auto sharedPreferences = connectionToWebProcess().sharedPreferencesForWebProcess();
    if (!sharedPreferences || sharedPreferences->ignoreIframeEmbeddingProtectionsEnabled)
        return false;

#if USE(QUICK_LOOK)
    if (PreviewConverter::supportsMIMEType(response.mimeType()))
        return false;
#endif

    auto url = response.url();
    auto contentSecurityPolicy = makeUnique<ContentSecurityPolicy>(URL { url }, this, this);
    contentSecurityPolicy->didReceiveHeaders(ContentSecurityPolicyResponseHeaders { response }, originalRequest().httpReferrer());
    if (!contentSecurityPolicy->allowFrameAncestors(m_parameters.frameAncestorOrigins, url))
        return true;

    if (shouldInterruptNavigationForCrossOriginEmbedderPolicy(response))
        return true;

    if (!contentSecurityPolicy->overridesXFrameOptions()) {
        String xFrameOptions = response.httpHeaderField(HTTPHeaderName::XFrameOptions);
        if (!xFrameOptions.isNull() && shouldInterruptLoadForXFrameOptions(xFrameOptions, response.url())) {
            String errorMessage = makeString("Refused to display '"_s, response.url().stringCenterEllipsizedToLength(), "' in a frame because it set 'X-Frame-Options' to '"_s, xFrameOptions, "'."_s);
            send(Messages::WebPage::AddConsoleMessage { frameID(),  MessageSource::Security, MessageLevel::Error, errorMessage, coreIdentifier() }, pageID());
            return true;
        }
    }

    return false;
}

bool NetworkResourceLoader::shouldInterruptNavigationForCrossOriginEmbedderPolicy(const ResourceResponse& response)
{
    ASSERT(isMainResource());

    // https://html.spec.whatwg.org/multipage/origin.html#check-a-navigation-response's-adherence-to-its-embedder-policy
    if (isCompatibleWithCrossOriginIsolation(m_parameters.parentCrossOriginEmbedderPolicy.value) || isCompatibleWithCrossOriginIsolation(m_parameters.parentCrossOriginEmbedderPolicy.reportOnlyValue)) {
        // A parent can only have an embedder policy in a secure context, so only the response URL matters.
        auto isSecureContext = WebCore::SecurityOrigin::create(response.url())->isPotentiallyTrustworthy() ? WebCore::IsSecureContext::Yes : WebCore::IsSecureContext::No;
        auto responseCOEP = WebCore::obtainCrossOriginEmbedderPolicy(response, isSecureContext, connectionToWebProcess().credentiallessSupport(), nullptr);
        if (isCompatibleWithCrossOriginIsolation(m_parameters.parentCrossOriginEmbedderPolicy.reportOnlyValue) && !isCompatibleWithCrossOriginIsolation(responseCOEP.value))
            sendCOEPInheritenceViolation(*this, m_parameters.parentFrameURL.isValid() ? m_parameters.parentFrameURL : aboutBlankURL(), m_parameters.parentCrossOriginEmbedderPolicy.reportOnlyReportingEndpoint, COEPDisposition::Reporting, "navigation"_s, m_firstResponseURL);

        if (isCompatibleWithCrossOriginIsolation(m_parameters.parentCrossOriginEmbedderPolicy.value) && !isCompatibleWithCrossOriginIsolation(responseCOEP.value)) {
            String errorMessage = makeString("Refused to display '"_s, response.url().stringCenterEllipsizedToLength(), "' in a frame because of Cross-Origin-Embedder-Policy."_s);
            send(Messages::WebPage::AddConsoleMessage { frameID(),  MessageSource::Security, MessageLevel::Error, errorMessage, coreIdentifier() }, pageID());
            sendCOEPInheritenceViolation(*this, m_parameters.parentFrameURL.isValid() ? m_parameters.parentFrameURL : aboutBlankURL(), m_parameters.parentCrossOriginEmbedderPolicy.reportingEndpoint, COEPDisposition::Enforce, "navigation"_s, m_firstResponseURL);
            return true;
        }
    }

    return false;
}

// https://html.spec.whatwg.org/multipage/origin.html#check-a-global-object's-embedder-policy
bool NetworkResourceLoader::shouldInterruptWorkerLoadForCrossOriginEmbedderPolicy(const ResourceResponse& response)
{
    if (m_parameters.options.destination != FetchOptions::Destination::Worker)
        return false;

    if (isCompatibleWithCrossOriginIsolation(m_parameters.crossOriginEmbedderPolicy.value) || isCompatibleWithCrossOriginIsolation(m_parameters.crossOriginEmbedderPolicy.reportOnlyValue)) {
        // An owner can only have an embedder policy in a secure context, which its worker inherits.
        auto responseCOEP = WebCore::obtainCrossOriginEmbedderPolicy(response, WebCore::IsSecureContext::Yes, connectionToWebProcess().credentiallessSupport(), nullptr);
        if (isCompatibleWithCrossOriginIsolation(m_parameters.crossOriginEmbedderPolicy.reportOnlyValue) && !isCompatibleWithCrossOriginIsolation(responseCOEP.value))
            sendCOEPInheritenceViolation(*this, contextURLForReport(), m_parameters.crossOriginEmbedderPolicy.reportOnlyReportingEndpoint, COEPDisposition::Reporting, "worker initialization"_s, m_firstResponseURL);

        if (isCompatibleWithCrossOriginIsolation(m_parameters.crossOriginEmbedderPolicy.value) && !isCompatibleWithCrossOriginIsolation(responseCOEP.value)) {
            String errorMessage = makeString("Refused to load '"_s, response.url().stringCenterEllipsizedToLength(), "' worker because of Cross-Origin-Embedder-Policy."_s);
            send(Messages::WebPage::AddConsoleMessage { frameID(),  MessageSource::Security, MessageLevel::Error, errorMessage, coreIdentifier() }, pageID());
            sendCOEPInheritenceViolation(*this, contextURLForReport(), m_parameters.crossOriginEmbedderPolicy.reportingEndpoint, COEPDisposition::Enforce, "worker initialization"_s, m_firstResponseURL);
            return true;
        }
    }

    return false;
}

std::optional<ResourceError> NetworkResourceLoader::doCrossOriginEmbedderPolicyHandlingOfNavigationResponse(const ResourceResponse& response)
{
    if (!isMainResource() || !shouldInterruptNavigationForCrossOriginEmbedderPolicy(response))
        return std::nullopt;
    return ResourceError { errorDomainWebKitInternal, 0, response.url(), "Navigation was blocked by Cross-Origin-Embedder-Policy"_s, ResourceError::Type::AccessControl };
}

// https://html.spec.whatwg.org/multipage/browsing-the-web.html#process-a-navigate-fetch (Step 12.5.6)
std::optional<ResourceError> NetworkResourceLoader::doCrossOriginOpenerHandlingOfResponse(const ResourceResponse& response)
{
    // COOP only applies to top-level browsing contexts.
    if (!isMainFrameLoad())
        return std::nullopt;

    if (!m_parameters.isCrossOriginOpenerPolicyEnabled)
        return std::nullopt;

    std::unique_ptr<ContentSecurityPolicy> contentSecurityPolicy;
    if (!response.httpHeaderField(HTTPHeaderName::ContentSecurityPolicy).isNull()) {
        contentSecurityPolicy = makeUnique<ContentSecurityPolicy>(URL { response.url() }, nullptr, this);
        contentSecurityPolicy->didReceiveHeaders(ContentSecurityPolicyResponseHeaders { response }, originalRequest().httpReferrer(), ContentSecurityPolicy::ReportParsingErrors::No);
    }

    if (!m_currentCoopEnforcementResult) {
        auto sourceOrigin = m_parameters.sourceOrigin ? Ref { *m_parameters.sourceOrigin } : SecurityOrigin::createOpaque();
        m_currentCoopEnforcementResult = CrossOriginOpenerPolicyEnforcementResult::from(m_parameters.documentURL, WTF::move(sourceOrigin), m_parameters.sourceCrossOriginOpenerPolicy, m_parameters.navigationRequester, m_parameters.openerURL);
    }

    m_currentCoopEnforcementResult = WebCore::doCrossOriginOpenerHandlingOfResponse(*this, response, m_parameters.navigationRequester, CheckedPtr { contentSecurityPolicy }, m_parameters.effectiveSandboxFlags, originalRequest().httpReferrer(), m_parameters.isDisplayingInitialEmptyDocument, *m_currentCoopEnforcementResult, connectionToWebProcess().credentiallessSupport());
    if (!m_currentCoopEnforcementResult)
        return ResourceError { errorDomainWebKitInternal, 0, response.url(), "Navigation was blocked by Cross-Origin-Opener-Policy"_s, ResourceError::Type::AccessControl };
    return std::nullopt;
}

void NetworkResourceLoader::recordLocalNetworkAccessFrame(NetworkConnectionToWebProcess& connection, const ResourceResponse& response)
{
    if (!isMainResource() || !connection.localNetworkAccessEnabled() || !(response.url().protocolIsInHTTPFamily() || response.url().protocolIsFile()))
        return;
    connection.recordLocalNetworkAccessFrame(m_parameters.webFrameID, { response.ipAddressSpace(), SecurityOriginData::fromURL(response.url()) });
}

void NetworkResourceLoader::addPendingClientSettings(NetworkConnectionToWebProcess& connection, const ResourceResponse& response)
{
    auto resultingClientIdentifier = m_parameters.options.resultingClientIdentifier;
    if (!isMainResource() || !resultingClientIdentifier || !response.url().protocolIsInHTTPFamily())
        return;

    if (response.httpStatusCode() == httpStatus204NoContent || response.httpStatusCode() == httpStatus205ResetContent)
        return;

    ContentSecurityPolicyResponseHeaders contentSecurityPolicyResponseHeaders { response };
    bool ancestorsAreTrustworthy = std::ranges::all_of(m_parameters.frameAncestorOrigins, [](auto& ancestorOrigin) {
        return ancestorOrigin->isPotentiallyTrustworthy();
    });
    auto isSecureContext = ancestorsAreTrustworthy && SecurityOrigin::create(response.url())->isPotentiallyTrustworthy() ? IsSecureContext::Yes : IsSecureContext::No;
    auto credentiallessSupport = connection.credentiallessSupport();
    auto& preferences = connection.sharedPreferencesForWebProcessValue();
    auto ipAddressSpace = response.ipAddressSpace();

    connection.addPendingClientSettings(*resultingClientIdentifier, {
        .origin = SecurityOriginData::fromURL(response.url()),
        .policyContainer = {
            .contentSecurityPolicyResponseHeaders = WTF::move(contentSecurityPolicyResponseHeaders),
            .crossOriginEmbedderPolicy = obtainCrossOriginEmbedderPolicy(response, isSecureContext, credentiallessSupport, nullptr),
            .crossOriginOpenerPolicy = isMainFrameLoad() && m_parameters.isCrossOriginOpenerPolicyEnabled ? obtainCrossOriginOpenerPolicy(response, credentiallessSupport) : CrossOriginOpenerPolicy { },
            .documentIsolationPolicy = preferences.documentIsolationPolicyEnabled && preferences.siteIsolationEnabled ? obtainDocumentIsolationPolicy(response, isSecureContext, credentiallessSupport) : DocumentIsolationPolicy { },
            .referrerPolicy = parseReferrerPolicy(response.httpHeaderField(HTTPHeaderName::ReferrerPolicy), ReferrerPolicySource::HTTPHeader).value_or(ReferrerPolicy::Default),
            .ipAddressSpace = ipAddressSpace == IPAddressSpace::Unknown ? IPAddressSpace::Public : ipAddressSpace,
        },
    });
}

void NetworkResourceLoader::checkLocalNetworkAccess(const ResourceRequest& request, const URL& currentURL, IPAddressSpace connectionAddressSpace, CompletionHandler<void(std::optional<ResourceError>)>&& completionHandler)
{
    if (!WebCore::canDetermineConnectionAddressSpace() || !connectionToWebProcess().localNetworkAccessEnabled())
        return completionHandler(std::nullopt);

    // A web process can label any load as a main frame load, so only trust the label for a load that started at its own validated first party.
    if (isMainFrameLoad() && RegistrableDomain { originalRequest().url() } == RegistrableDomain { originalRequest().firstPartyForCookies() })
        return completionHandler(std::nullopt);

    CheckedPtr networkSession = protect(connectionToWebProcess())->networkSession();
    if (!networkSession)
        return completionHandler(std::nullopt);

    auto clientAddressSpace = m_parameters.clientAddressSpace;
    auto clientIsSecureContext = m_parameters.clientIsSecureContext;
    auto localNetworkAllowedByPermissionsPolicy = m_parameters.localNetworkAllowedByPermissionsPolicy;
    auto loopbackNetworkAllowedByPermissionsPolicy = m_parameters.loopbackNetworkAllowedByPermissionsPolicy;
    auto sourceOrigin = m_parameters.sourceOrigin ? m_parameters.sourceOrigin->data() : SecurityOriginData { };
    auto topOrigin = m_parameters.topOrigin ? m_parameters.topOrigin->data() : SecurityOriginData { };

    // A frame navigation is judged against the document that initiated it, not the one being navigated away from.
    if (isMainResource()) {
        auto& requester = m_parameters.navigationRequester;
        if (!requester) {
            clientAddressSpace = IPAddressSpace::Public;
            clientIsSecureContext = false;
        } else {
            clientAddressSpace = requester->policyContainer.ipAddressSpace;
            clientIsSecureContext = requester->isSecureContext;
            localNetworkAllowedByPermissionsPolicy = requester->localNetworkAllowedByPermissionsPolicy;
            loopbackNetworkAllowedByPermissionsPolicy = requester->loopbackNetworkAllowedByPermissionsPolicy;
            sourceOrigin = requester->securityOrigin->data();
            topOrigin = requester->topOrigin->data();
        }
    }

    Ref connection = connectionToWebProcess();
    std::optional<FrameIdentifier> clientFrameID;
    std::optional<FrameIdentifier> clientParentFrameID;
    if (!isMainResource()) {
        clientFrameID = m_parameters.webFrameID;
        clientParentFrameID = m_parameters.parentFrameID;
    } else if (m_parameters.navigationRequester)
        clientFrameID = m_parameters.navigationRequester->frameID;

    RefPtr<NetworkConnectionToWebProcess> clientConnection = connection.ptr();
    if (isMainResource() && m_parameters.navigationRequester && m_parameters.navigationRequester->processIdentifier) {
        auto requesterProcess = *m_parameters.navigationRequester->processIdentifier;
        if (requesterProcess != connection->webProcessIdentifier() && NetworkProcess::singleton().allowsWebPageProxyIdentifier(requesterProcess, webPageProxyID()))
            clientConnection = NetworkProcess::singleton().webProcessConnection(requesterProcess);
    }
    auto record = clientFrameID && clientConnection ? clientConnection->localNetworkAccessFrameRecord(*clientFrameID, clientParentFrameID) : std::nullopt;
    bool recordMatchesClient = record && record->origin == sourceOrigin;
    if (!recordMatchesClient)
        sourceOrigin = SecurityOriginData::createOpaque();
    auto recordedAddressSpace = recordMatchesClient && record->addressSpace != IPAddressSpace::Unknown ? record->addressSpace : IPAddressSpace::Public;
    if (isLessPublicThan(clientAddressSpace, recordedAddressSpace))
        clientAddressSpace = recordedAddressSpace;

    auto topOriginDomain = RegistrableDomain::uncheckedCreateFromHost(topOrigin.host());
    bool topOriginIsAllowed = !topOrigin.isOpaque() && !topOriginDomain.isEmpty() && NetworkProcess::singleton().allowsFirstPartyForCookies(connection->webProcessIdentifier(), topOriginDomain);
    clientIsSecureContext = clientIsSecureContext && topOriginIsAllowed && shouldTreatAsPotentiallyTrustworthy(sourceOrigin.toURL());

    auto clientOrigin = ClientOrigin { topOrigin, sourceOrigin };
    auto requirement = WebCore::checkLocalNetworkAccess(request, currentURL, connectionAddressSpace, clientAddressSpace,
        clientIsSecureContext, clientOrigin, localNetworkAllowedByPermissionsPolicy, loopbackNetworkAllowedByPermissionsPolicy);

    auto finish = [this, protectedThis = Ref { *this }, url = currentURL, completionHandler = WTF::move(completionHandler)](std::optional<ResourceError> error) mutable {
        // A rejected fetch surfaces as a bare TypeError, so the reason would otherwise be invisible.
        if (error) {
            send(Messages::WebPage::AddConsoleMessage { frameID(), MessageSource::Security, MessageLevel::Error,
                makeString("Blocked a local network request to '"_s, url.stringCenterEllipsizedToLength(), "' because "_s, error->localizedDescription(), "."_s), coreIdentifier() }, pageID());
        }
        completionHandler(WTF::move(error));
    };

    if (!requirement)
        return finish(WTF::move(requirement.error()));
    if (*requirement == LocalNetworkAccessRequirement::None)
        return finish(std::nullopt);

    networkSession->requestLocalNetworkAccessPermission(webPageProxyID(), clientOrigin, connectionAddressSpace, [finish = WTF::move(finish), url = request.url()](WebCore::PermissionState state) mutable {
        finish(localNetworkAccessPermissionError(url, state));
    });
}

void NetworkResourceLoader::processClearSiteDataHeader(const WebCore::ResourceResponse& response, CompletionHandler<void()>&& completionHandler)
{
    if (!m_parameters.isClearSiteDataHeaderEnabled)
        return completionHandler();

    auto clearSiteDataValues = parseClearSiteDataHeader(response);
    OptionSet<WebsiteDataType> typesToRemove;
    if (clearSiteDataValues.contains(ClearSiteDataValue::Cache))
        typesToRemove.add({ WebsiteDataType::DiskCache, WebsiteDataType::MemoryCache });
    if (clearSiteDataValues.contains(ClearSiteDataValue::Cookies))
        typesToRemove.add(WebsiteDataType::Cookies);
    if (clearSiteDataValues.contains(ClearSiteDataValue::Storage)) {
        typesToRemove.add({ WebsiteDataType::LocalStorage, WebsiteDataType::SessionStorage, WebsiteDataType::IndexedDBDatabases, WebsiteDataType::DOMCache, WebsiteDataType::FileSystem, WebsiteDataType::WebSQLDatabases });
        typesToRemove.add(WebsiteDataType::ServiceWorkerRegistrations);
    }

    bool shouldReloadExecutionContexts = m_parameters.isClearSiteDataExecutionContextEnabled && clearSiteDataValues.contains(ClearSiteDataValue::ExecutionContexts);
    if (!typesToRemove && !shouldReloadExecutionContexts)
        return completionHandler();

    LOADER_RELEASE_LOG("processClearSiteDataHeader: BEGIN");

    auto origin = SecurityOrigin::create(response.url())->data();
    ClientOrigin clientOrigin {
        m_parameters.topOrigin ? m_parameters.topOrigin->data() : origin,
        origin
    };

    auto callbackAggregator = CallbackAggregator::create([weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)]() mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completionHandler();

        LOADER_RELEASE_LOG_WITH_THIS(protectedThis, "processClearSiteDataHeader: END");
        completionHandler();
    });
    if (typesToRemove)
        protect(NetworkProcess::singleton())->deleteWebsiteDataForOrigin(sessionID(), typesToRemove, clientOrigin, [callbackAggregator] { });

    if (WebsiteDataStore::computeWebProcessAccessTypeForDataRemoval(typesToRemove, sessionID().isEphemeral()) != WebsiteDataStore::ProcessAccessType::None)
        protect(NetworkProcess::singleton())->parentProcessConnection()->sendWithAsyncReply(Messages::NetworkProcessProxy::DeleteWebsiteDataInWebProcessesForOrigin(typesToRemove, clientOrigin, sessionID(), webPageProxyID()), [callbackAggregator] { });

    if (shouldReloadExecutionContexts) {
        std::optional<WebCore::FrameIdentifier> triggeringFrame;
        if (isMainResource())
            triggeringFrame = frameID();
        protect(NetworkProcess::singleton())->parentProcessConnection()->sendWithAsyncReply(Messages::NetworkProcessProxy::ReloadExecutionContextsForOrigin(clientOrigin, sessionID(), triggeringFrame), [callbackAggregator] { });
    }
}

static const String* stringBareItem(const RFC8941::ItemOrInnerList& value)
{
    auto* bareItem = std::get_if<RFC8941::BareItem>(&value);
    return bareItem ? std::get_if<String>(bareItem) : nullptr;
}

// https://fetch.spec.whatwg.org/#http-network-compression-dictionary-fetch step 14-15.
// To be added with https://github.com/whatwg/fetch/pull/1854
static bool isCompressionDictionaryEncoded(const ResourceResponse& response)
{
    auto contentEncoding = response.httpHeaderField(HTTPHeaderName::ContentEncoding);
    for (auto coding : StringView { contentEncoding }.split(',')) {
        auto trimmedCoding = coding.trim(isASCIIWhitespace<char16_t>);
        if (equalLettersIgnoringASCIICase(trimmedCoding, "dcb"_s) || equalLettersIgnoringASCIICase(trimmedCoding, "dcz"_s))
            return true;
    }
    return false;
}

// https://fetch.spec.whatwg.org/#http-network-or-cache-fetch step 19, and
// https://www.rfc-editor.org/rfc/rfc9842#name-use-as-dictionary.
void NetworkResourceLoader::processUseAsDictionaryHeader(const ResourceResponse& response)
{
    if (response.tainting() == ResourceResponse::Tainting::Opaque)
        return;

    auto header = response.httpHeaderField(HTTPHeaderName::UseAsDictionary);
    if (header.isEmpty())
        return;

    auto dictionaryValue = RFC8941::parseDictionaryStructuredFieldValue(header);
    if (!dictionaryValue)
        return;

    NetworkCache::CompressionDictionaryEntry::Info info;
    for (auto& [name, valueAndParameters] : borrow(*dictionaryValue)) {
        auto& value = valueAndParameters.first;
        if (name == "match"_s) {
            auto* match = stringBareItem(value);
            if (!match)
                return;
            info.match = *match;
        } else if (name == "id"_s) {
            static constexpr unsigned maximumDictionaryIdLength = 1024;
            auto* id = stringBareItem(value);
            if (!id || !id->containsOnlyASCII() || id->length() > maximumDictionaryIdLength)
                return;
            info.id = *id;
        } else if (name == "type"_s) {
            auto* bareItem = std::get_if<RFC8941::BareItem>(&value);
            auto* type = bareItem ? std::get_if<RFC8941::Token>(bareItem) : nullptr;
            if (!type || type->string() != "raw"_s)
                return;
        } else if (name == "match-dest"_s) {
            auto* matchDest = std::get_if<RFC8941::InnerList>(&value);
            if (!matchDest)
                return;
            for (auto& [item, parameters] : borrow(*matchDest)) {
                auto* destinationString = std::get_if<String>(&item);
                if (!destinationString)
                    return;
                if (auto destination = NetworkCache::parseFetchDestination(*destinationString))
                    info.matchDest.add(*destination);
            }
            // An empty list matches every destination; a list of only unsupported ones matches none.
            if (!matchDest->isEmpty() && info.matchDest.isEmpty())
                return;
        }
    }

    if (info.match.isEmpty())
        return;

    auto& url = m_networkLoad ? m_networkLoad->currentRequest().url() : originalRequest().url();
    if (!url.protocolIs("https"_s))
        return;

    auto patternResult = URLPattern::createWithoutRegExpSupport(info.match, String { url.string() }, { });
    if (patternResult.hasException())
        return;

    Ref pattern = patternResult.releaseReturnValue();
    auto port = url.port();
    if (pattern->protocol() != url.protocol() || pattern->hostname() != url.host() || pattern->port() != (port ? String::number(*port) : emptyString()))
        return;

    // The record keeps the lifetime the response allowed rather than the response, so that a
    // dictionary can be matched without decoding one. https://www.rfc-editor.org/rfc/rfc9842#name-dictionary-freshness-requir
    if (response.cacheControlContainsNoCache())
        return;
    auto responseTimestamp = WallTime::now();
    auto lifetime = computeFreshnessLifetimeForHTTPFamily(response, responseTimestamp);
    if (!response.cacheControlContainsMustRevalidate()) {
        CheckedPtr networkSession = protect(connectionToWebProcess())->networkSession();
        if (auto staleWhileRevalidate = response.cacheControlStaleWhileRevalidate(); staleWhileRevalidate && networkSession && networkSession->isStaleWhileRevalidateEnabled())
            lifetime += *staleWhileRevalidate;
    }
    auto currentAge = computeCurrentAge(response, responseTimestamp);
    if (lifetime <= currentAge)
        return;
    info.expirationTime = responseTimestamp + (lifetime - currentAge);

    m_compressionDictionaryInfoForCache = WTF::move(info);
}

void NetworkResourceLoader::storeCompressionDictionaryIfNeeded(const ResourceResponse& response, RefPtr<WebCore::FragmentedSharedBuffer>&& body)
{
    if (!m_compressionDictionaryInfoForCache || !body)
        return;

    LOADER_RELEASE_LOG("storeCompressionDictionaryIfNeeded: Storing compression dictionary in HTTP disk cache");
    auto info = std::exchange(m_compressionDictionaryInfoForCache, std::nullopt);
    protect(m_cache)->storeCompressionDictionary(m_networkLoad ? m_networkLoad->currentRequest() : originalRequest(), response, WTF::move(body), WTF::move(*info));
}

NODELETE static BrowsingContextGroupSwitchDecision toBrowsingContextGroupSwitchDecision(const std::optional<CrossOriginOpenerPolicyEnforcementResult>& currentCoopEnforcementResult)
{
    if (!currentCoopEnforcementResult || !currentCoopEnforcementResult->needsBrowsingContextGroupSwitch)
        return BrowsingContextGroupSwitchDecision::StayInGroup;
    if (currentCoopEnforcementResult->crossOriginOpenerPolicy.value == CrossOriginOpenerPolicyValue::SameOriginPlusCOEP)
        return BrowsingContextGroupSwitchDecision::NewIsolatedGroup;
    return BrowsingContextGroupSwitchDecision::NewSharedGroup;
}

void NetworkResourceLoader::didReceiveInformationalResponse(ResourceResponse&& response)
{
    if (response.httpStatusCode() == httpStatus103EarlyHints)
        handleEarlyHintsResponse(WTF::move(response));
}

void NetworkResourceLoader::handleEarlyHintsResponse(ResourceResponse&& response)
{
    // Acting on early hints at all is a UA policy (other browsers apply the same limits); the specs
    // permit them more broadly. HTTP/1.x is declined because of the interim-response framing /
    // cross-origin disclosure hazard in RFC 8297 section 3
    // (https://www.rfc-editor.org/rfc/rfc8297#section-3); the https and main-frame limits are ours,
    // to keep the initial surface small.
    if (!isMainFrameLoad() || response.url().protocol() != "https"_s || response.httpVersion().startsWith("HTTP/1"_s))
        return;

    // Honor only the first 103. Per HTML's "create navigation params by fetching", its
    // processEarlyHintsResponse sets commitEarlyHints only while it is null, so a later 103 is ignored.
    // https://html.spec.whatwg.org/multipage/browsing-the-web.html#create-navigation-params-by-fetching
    if (m_hasReceivedEarlyHints)
        return;
    m_hasReceivedEarlyHints = true;

    auto headerValue = response.httpHeaderField(HTTPHeaderName::Link);
    if (headerValue.isEmpty())
        return;

    auto url = response.url();
    auto contentSecurityPolicy = makeUnique<ContentSecurityPolicy>(URL { url }, this, nullptr);
    contentSecurityPolicy->didReceiveHeaders(ContentSecurityPolicyResponseHeaders { response }, originalRequest().httpReferrer());

    auto documentReferrerPolicy = parseReferrerPolicy(response.httpHeaderField(HTTPHeaderName::ReferrerPolicy), ReferrerPolicySource::HTTPHeader).value_or(ReferrerPolicy::Default);

    LinkHeaderSet headerSet(headerValue);
    unsigned preloadCount = 0;
    for (const auto& header : headerSet) {
        if (!header.valid() || header.url().isEmpty() || header.rel().isEmpty() || header.isViewportDependent())
            continue;

        if (equalLettersIgnoringASCIICase(header.rel(), "preconnect"_s))
            startPreconnectTask(url, header, *contentSecurityPolicy);
        else if (equalLettersIgnoringASCIICase(header.rel(), "preload"_s)) {
            // Cap the fetches we issue, not just the entries the cache keeps.
            if (preloadCount >= EarlyHintsPreloadCache::maxPreloadsPerNavigation)
                continue;
            ++preloadCount;
            startPreloadTask(url, header, *contentSecurityPolicy, documentReferrerPolicy);
        }
    }
}

ResourceRequest NetworkResourceLoader::constructPreconnectRequest(const ResourceRequest& originalRequest, const URL& url)
{
    ResourceRequest request { URL { url } };

    // firstPartyForCookies and user agent are part of the HTTP socket pool keys in CFNetwork: rdar://59434166
    auto firstPartyForCookies = originalRequest.firstPartyForCookies();
    if (firstPartyForCookies.isValid())
        request.setFirstPartyForCookies(firstPartyForCookies);

    auto userAgent = originalRequest.httpUserAgent();
    if (!userAgent.isEmpty())
        request.setHTTPUserAgent(userAgent);

    return request;
}

void NetworkResourceLoader::startPreconnectTask(const URL& baseURL, const LinkHeader& header, const ContentSecurityPolicy& contentSecurityPolicy)
{
#if ENABLE(SERVER_PRECONNECT)
    if (!parameters().linkPreconnectEarlyHintsEnabled)
        return;

    URL url(baseURL, header.url().impl());
    if (!url.isValid() || url.protocol() != "https"_s)
        return;

    if (!contentSecurityPolicy.allowConnectToSource(url, { }, ContentSecurityPolicy::RedirectResponseReceived::No, originalRequest().url()))
        return;

    auto parameters = this->parameters().networkLoadParameters();
    parameters.request = constructPreconnectRequest(originalRequest(), url);
    parameters.storedCredentialsPolicy = equalLettersIgnoringASCIICase(header.crossOrigin(), "anonymous"_s) ? StoredCredentialsPolicy::DoNotUse : StoredCredentialsPolicy::Use;
    parameters.contentSniffingPolicy = ContentSniffingPolicy::DoNotSniffContent;
    parameters.contentEncodingSniffingPolicy = ContentEncodingSniffingPolicy::Default;
    parameters.shouldPreconnectOnly = PreconnectOnly::Yes;
    parameters.isMainFrameNavigation = false;
    parameters.mainResourceNavigationDataForAnyFrame = std::nullopt;
    parameters.needsCertificateInfo = false;

    startPreconnectTaskAfterContentRuleListCheck(WTF::move(parameters), baseURL);
#else
    UNUSED_PARAM(baseURL);
    UNUSED_PARAM(header);
    UNUSED_PARAM(contentSecurityPolicy);
#endif // ENABLE(SERVER_PRECONNECT)
}

void NetworkResourceLoader::startPreconnectTaskAfterContentRuleListCheck(NetworkLoadParameters&& parameters, const URL& mainDocumentURL)
{
#if ENABLE(SERVER_PRECONNECT)
#if ENABLE(CONTENT_EXTENSIONS)
    // Without an identifier we cannot tell which content rule lists apply, so fail closed: a
    // preconnect is only an optimization, while issuing one puts a DNS query and a TLS ClientHello
    // carrying the target's SNI on the wire.
    auto userContentControllerIdentifier = this->parameters().userContentControllerIdentifier;
    if (!userContentControllerIdentifier)
        return;

    // This is a main-frame navigation (handleEarlyHintsResponse bails out otherwise), so the
    // navigation's own URL is both the main document URL and the frame URL, matching what
    // ContentExtensionsBackend::processContentRuleListsForLoad computes for the renderer-side path.
    protect(protect(NetworkProcess::singleton())->networkContentRuleListManager())->contentExtensionsBackend(*userContentControllerIdentifier, [protectedThis = Ref { *this }, parameters = WTF::move(parameters), mainDocumentURL = URL { mainDocumentURL }](auto& backend) mutable {
        auto url = parameters.request.url();
        auto results = backend.processContentRuleListsForPingLoad(url, mainDocumentURL, mainDocumentURL, parameters.request.httpMethod(), ContentExtensions::ContentExtensionsBackend::MainFrameContext::Yes);
        if (results.shouldBlock()) {
            protectedThis->addConsoleMessage(MessageSource::ContentBlocker, MessageLevel::Info, makeString("Content blocker prevented frame displaying "_s, protect(mainDocumentURL.string()), " from preconnecting to "_s, protect(url.string()), " due to early hint"_s));
            return;
        }
        ContentExtensions::applyResultsToRequest(WTF::move(results), nullptr, parameters.request);

        protectedThis->startPreconnectTaskIgnoringContentRuleLists(WTF::move(parameters));
    });
#else
    UNUSED_PARAM(mainDocumentURL);
    startPreconnectTaskIgnoringContentRuleLists(WTF::move(parameters));
#endif // ENABLE(CONTENT_EXTENSIONS)
#else
    UNUSED_PARAM(parameters);
    UNUSED_PARAM(mainDocumentURL);
#endif // ENABLE(SERVER_PRECONNECT)
}

void NetworkResourceLoader::startPreconnectTaskIgnoringContentRuleLists(NetworkLoadParameters&& parameters)
{
#if ENABLE(SERVER_PRECONNECT)
    CheckedPtr networkSession = protect(connectionToWebProcess())->networkSession();
    if (!networkSession)
        return;

    auto url = parameters.request.url();
    Ref preconnectTask = PreconnectTask::create(*networkSession, WTF::move(parameters));
    preconnectTask->start();

    addConsoleMessage(MessageSource::Network, MessageLevel::Info, makeString("Preconnecting to "_s, protect(url.string()), " due to early hint"_s));
#else
    UNUSED_PARAM(parameters);
#endif // ENABLE(SERVER_PRECONNECT)
}

void NetworkResourceLoader::startPreloadTask(const URL& baseURL, const LinkHeader& header, const ContentSecurityPolicy& contentSecurityPolicy, ReferrerPolicy documentReferrerPolicy)
{
    auto sharedPreferences = connectionToWebProcess().sharedPreferencesForWebProcess();
    if (!sharedPreferences || !sharedPreferences->linkPreloadEarlyHintsEnabled)
        return;

    auto destination = header.as();
    URL url(baseURL, header.url().impl());
    if (!url.isValid() || url.protocol() != "https"_s)
        return;

    auto contentSecurityPolicyDecision = contentSecurityPolicy.decisionForSupportedPreload(destination, url);
    if (!contentSecurityPolicyDecision) {
        addConsoleMessage(MessageSource::Network, MessageLevel::Warning, makeString("Ignoring early hint preload with unsupported `as` value: "_s, destination));
        return;
    }
    if (!*contentSecurityPolicyDecision)
        return;

    CheckedPtr networkSession = protect(connectionToWebProcess())->networkSession();
    if (!networkSession)
        return;

    // Tag with the 103's origin so a later cross-origin navigation can't consume these preloads.
    auto hintingOrigin = SecurityOriginData::fromURL(baseURL);

    // A matching service worker will intercept subresource fetches, making speculative network preloads wasteful.
    if (RefPtr swServer = networkSession->swServer(); swServer && swServer->isImportCompletedForOrigin(hintingOrigin) && swServer->doRegistrationMatchingSync(hintingOrigin, baseURL))
        return;

    // Match the consumer's crossorigin semantics so the preload is reusable.
    const auto& crossOrigin = header.crossOrigin();
    auto mode = crossOrigin.isNull() ? FetchOptions::Mode::NoCors : FetchOptions::Mode::Cors;
    auto effectiveStoredCredentialsPolicy = StoredCredentialsPolicy::Use;
    // Anonymous (and any invalid keyword) means same-origin credentials; only use-credentials includes them.
    if (mode == FetchOptions::Mode::Cors && !equalLettersIgnoringASCIICase(crossOrigin, "use-credentials"_s))
        effectiveStoredCredentialsPolicy = hintingOrigin == SecurityOriginData::fromURL(url) ? StoredCredentialsPolicy::Use : StoredCredentialsPolicy::DoNotUse;

    // Inherit the navigation's privacy and routing policy instead of hand-picking fields, so the
    // preload is issued under the same conditions as the load that will consume it.
    auto parameters = m_parameters.networkLoadParameters();
    parameters.contentSniffingPolicy = ContentSniffingPolicy::DoNotSniffContent;
    parameters.contentEncodingSniffingPolicy = ContentEncodingSniffingPolicy::Default;
    parameters.shouldPreconnectOnly = PreconnectOnly::No;
    // A preload is a subresource fetch, not the navigation that carried the 103.
    parameters.isMainFrameNavigation = false;
    parameters.mainResourceNavigationDataForAnyFrame = std::nullopt;
    // Match NetworkResourceLoader::storedCredentialsPolicy() so cache keys align.
    parameters.storedCredentialsPolicy = effectiveStoredCredentialsPolicy;
    if (parameters.storedCredentialsPolicy == StoredCredentialsPolicy::Use)
        parameters.storedCredentialsPolicy = m_networkLoadChecker->storedCredentialsPolicy();

    ResourceRequest request { URL { url } };
    // The consuming document is at baseURL; originalRequest() is stale across redirects.
    request.setFirstPartyForCookies(baseURL);
    request.setShouldBlockThirdPartyStorage(originalRequest().shouldBlockThirdPartyStorage());
    auto userAgent = originalRequest().httpUserAgent();
    if (!userAgent.isEmpty())
        request.setHTTPUserAgent(userAgent);
    request.setHTTPMethod("GET"_s);
    // A cors preload needs Origin so its response passes the consumer's CORS validation.
    if (mode == FetchOptions::Mode::Cors)
        request.setHTTPHeaderField(HTTPHeaderName::Origin, hintingOrigin.toString());

    // Match the Referer the consumer would send, so the preloaded response matches.
    auto referrerPolicy = documentReferrerPolicy;
    // An explicitly empty referrerpolicy parses to EmptyString, which generateReferrerHeader treats as
    // unreachable and would fall through to sending the full URL. Keep the document's policy instead.
    auto linkReferrerPolicy = parseReferrerPolicy(header.referrerPolicy(), ReferrerPolicySource::ReferrerPolicyAttribute);
    if (linkReferrerPolicy && *linkReferrerPolicy != ReferrerPolicy::EmptyString)
        referrerPolicy = *linkReferrerPolicy;
    auto referrer = SecurityPolicy::generateReferrerHeader(referrerPolicy, url, URL { baseURL.strippedForUseAsReferrer().string }, connectionToWebProcess().originAccessPatterns());
    if (!referrer.isEmpty())
        request.setHTTPHeaderField(HTTPHeaderName::Referer, referrer);

    parameters.request = WTF::move(request);

    startPreloadTaskAfterContentRuleListCheck(WTF::move(parameters), baseURL, WTF::move(hintingOrigin), destination.convertToASCIILowercase(), mode);
}

void NetworkResourceLoader::startPreloadTaskAfterContentRuleListCheck(NetworkLoadParameters&& parameters, const URL& mainDocumentURL, SecurityOriginData&& hintingOrigin, String&& destination, FetchOptions::Mode mode)
{
#if ENABLE(CONTENT_EXTENSIONS)
    auto userContentControllerIdentifier = this->parameters().userContentControllerIdentifier;
    if (!userContentControllerIdentifier)
        return;

    protect(protect(NetworkProcess::singleton())->networkContentRuleListManager())->contentExtensionsBackend(*userContentControllerIdentifier, [protectedThis = Ref { *this }, parameters = WTF::move(parameters), mainDocumentURL = URL { mainDocumentURL }, hintingOrigin = WTF::move(hintingOrigin), destination = WTF::move(destination), mode](auto& backend) mutable {
        auto url = parameters.request.url();
        auto results = backend.processContentRuleListsForPingLoad(url, mainDocumentURL, mainDocumentURL, parameters.request.httpMethod(), ContentExtensions::ContentExtensionsBackend::MainFrameContext::Yes);
        if (results.shouldBlock()) {
            protectedThis->addConsoleMessage(MessageSource::ContentBlocker, MessageLevel::Info, makeString("Content blocker prevented frame displaying "_s, protect(mainDocumentURL.string()), " from preloading "_s, protect(url.string()), " due to early hint"_s));
            return;
        }
        ContentExtensions::applyResultsToRequest(WTF::move(results), nullptr, parameters.request);

        protectedThis->startPreloadTaskIgnoringContentRuleLists(WTF::move(parameters), WTF::move(hintingOrigin), WTF::move(destination), mode);
    });
#else
    UNUSED_PARAM(mainDocumentURL);
    startPreloadTaskIgnoringContentRuleLists(WTF::move(parameters), WTF::move(hintingOrigin), WTF::move(destination), mode);
#endif // ENABLE(CONTENT_EXTENSIONS)
}

void NetworkResourceLoader::startPreloadTaskIgnoringContentRuleLists(NetworkLoadParameters&& parameters, SecurityOriginData&& hintingOrigin, String&& destination, FetchOptions::Mode mode)
{
    if (!m_hasReceivedEarlyHints)
        return;

    CheckedPtr networkSession = protect(connectionToWebProcess())->networkSession();
    if (!networkSession)
        return;

    auto requestForLookup = parameters.request;
    auto credentialsPolicyForLookup = parameters.storedCredentialsPolicy;
    auto isNavigatingToAppBoundDomain = parameters.isNavigatingToAppBoundDomain;
    auto allowPrivacyProxy = parameters.allowPrivacyProxy;
    auto advancedPrivacyProtections = parameters.advancedPrivacyProtections;
    auto frameID = globalFrameID();

    auto startPreload = [weakThis = WeakPtr { *this }, frameID, parameters = WTF::move(parameters), hintingOrigin = WTF::move(hintingOrigin), destination = WTF::move(destination), mode] mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || !protectedThis->m_hasReceivedEarlyHints)
            return;

        CheckedPtr networkSession = protect(protectedThis->connectionToWebProcess())->networkSession();
        if (!networkSession)
            return;

        // The final response may have arrived with a stricter CSP while async checks ran.
        if (!protectedThis->m_response.isNull()) {
            const auto& finalResponse = protectedThis->m_cacheEntryForValidation ? protectedThis->m_cacheEntryForValidation->response() : protectedThis->m_response;
            auto contentSecurityPolicy = makeUnique<ContentSecurityPolicy>(URL { finalResponse.url() }, protectedThis.get(), nullptr);
            contentSecurityPolicy->didReceiveHeaders(ContentSecurityPolicyResponseHeaders { finalResponse }, protectedThis->originalRequest().httpReferrer(), ContentSecurityPolicy::ReportParsingErrors::No);
            if (!contentSecurityPolicy->decisionForSupportedPreload(destination, parameters.request.url()).value_or(false))
                return;
        }

        networkSession->earlyHintsPreloadCache()->registerNavigation(frameID, hintingOrigin, parameters.request.cachePartition());

        auto url = parameters.request.url();
        auto storedCredentialsPolicy = parameters.storedCredentialsPolicy;
        Ref preloadTask = EarlyHintsPreloadTask::create(*networkSession, WTF::move(parameters), frameID, WTF::move(hintingOrigin), WTF::move(url), WTF::move(destination), mode, storedCredentialsPolicy);
        preloadTask->start();
    };

    // Avoid a redundant network fetch if a fresh copy is already in the HTTP disk cache.
    if (RefPtr cache = networkSession->cache()) {
        cache->retrieve(requestForLookup, credentialsPolicyForLookup, frameID, isNavigatingToAppBoundDomain, allowPrivacyProxy, advancedPrivacyProtections, [startPreload = WTF::move(startPreload)](auto entry, auto&&) mutable {
            if (entry && !entry->needsValidation() && !entry->hasReachedPrevalentResourceAgeCap() && !entry->redirectRequest())
                return;
            startPreload();
        });
        return;
    }

    startPreload();
}

void NetworkResourceLoader::didReceiveResponse(ResourceResponse&& receivedResponse, PrivateRelayed privateRelayed, ResponseCompletionHandler&& completionHandler)
{
#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    if (m_isProcessingResponse) {
        m_deferredMessages.append(DeferredResponse { WTF::move(receivedResponse), privateRelayed, WTF::move(completionHandler) });
        if (m_deferredMessages.size() > maximumDeferredMessageCount)
            failDueToExcessiveDeferredMessages();
        return;
    }

    // Claim the pipeline before any of the asynchronous steps below (e.g. processClearSiteDataHeader()), so a follow-up
    // message cannot overtake this response while it is still being processed. Released once this response is resolved,
    // which for a main resource is when the WebProcess answers ContinueDidReceiveResponse.
    m_isProcessingResponse = true;
    completionHandler = [weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)](PolicyAction policyAction) mutable {
        completionHandler(policyAction);
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->responseProcessingCompleted(policyAction);
    };
#endif

    LOADER_RELEASE_LOG("didReceiveResponse: (httpStatusCode=%d, MIMEType=%" PUBLIC_LOG_STRING ", expectedContentLength=%lld, hasCachedEntryForValidation=%d)", receivedResponse.httpStatusCode(), receivedResponse.mimeType(), receivedResponse.expectedContentLength(), !!m_cacheEntryForValidation);

#if ENABLE(CONTENT_FILTERING)
    if (m_contentFilter && !protect(m_contentFilter)->continueAfterResponseReceived(receivedResponse))
        return completionHandler(PolicyAction::Ignore);
#endif

    if (isMainResource())
        didReceiveMainResourceResponse(receivedResponse);

    setResolvedCNAMEChainIfNeeded(receivedResponse);
    m_response = WTF::move(receivedResponse);
    m_privateRelayed = privateRelayed;
    if (!m_firstResponseURL.isValid())
        m_firstResponseURL = m_response.url();

    Ref connection = m_connection;

    if (shouldCaptureExtraNetworkLoadMetrics()) {
        auto information = m_networkLoadChecker->takeNetworkLoadInformation();
        information.response = m_response;
        connection->addNetworkLoadInformation(coreIdentifier(), WTF::move(information));
    }

    if (CheckedPtr networkSession = m_response.url().protocolIs("https"_s) ? connection->networkSession() : nullptr) {
        if (auto metrics = computeResponseMetrics(m_response))
            networkSession->recordHTTPSConnectionTiming(*metrics);
    }

    auto resourceLoadInfo = this->resourceLoadInfo();
#if ENABLE(WK_WEB_EXTENSIONS)
    resourceLoadInfo.remoteIPAddress = directConnectionIPAddressForWebExtensions(m_response);
#endif

    auto isFetchOrXHR = [] (const ResourceLoadInfo& info) {
        return info.type == ResourceLoadInfo::Type::Fetch
            || info.type == ResourceLoadInfo::Type::XMLHTTPRequest;
    };

    auto isMediaMIMEType = [] (const String& mimeType) {
        return startsWithLettersIgnoringASCIICase(mimeType, "audio/"_s)
            || startsWithLettersIgnoringASCIICase(mimeType, "video/"_s)
            || equalLettersIgnoringASCIICase(mimeType, "application/octet-stream"_s);
    };

    if (!m_bufferedData
        && m_response.expectedContentLength() > static_cast<long long>(1 * MB)
        && isFetchOrXHR(resourceLoadInfo)
        && isMediaMIMEType(m_response.mimeType())) {
        m_bufferedData.empty();
        m_parameters.maximumBufferingTime = WebLoaderStrategy::mediaMaximumBufferingTime;
    }

    // For multipart/x-mixed-replace didReceiveResponseAsync gets called multiple times and buffering would require special handling.
    if (!isSynchronous() && m_response.isMultipart())
        m_bufferedData.reset();

    if (m_response.isMultipart()) {
        m_bufferedDataForCache.reset();
        m_compressionDictionaryInfoForCache.reset();
    }

    if (m_cacheEntryForValidation) {
        bool validationSucceeded = m_response.httpStatusCode() == httpStatus304NotModified;
        LOADER_RELEASE_LOG("didReceiveResponse: Received revalidation response (validationSucceeded=%d, wasCachedEntryRequestConditional=%d)", validationSucceeded, m_requestForCacheEntryValidation.isConditional());
        if (validationSucceeded) {
            m_cacheEntryForValidation = protect(m_cache)->update(m_requestForCacheEntryValidation, *m_cacheEntryForValidation, m_response, m_privateRelayed);
            if (protect(connectionToWebProcess())->compressionDictionaryEnabled()) {
                processUseAsDictionaryHeader(m_cacheEntryForValidation->response());
                storeCompressionDictionaryIfNeeded(m_cacheEntryForValidation->response(), m_cacheEntryForValidation->buffer());
            }
            // If the request was conditional then this revalidation was not triggered by the network cache and we pass the 304 response to WebCore.
            if (m_requestForCacheEntryValidation.isConditional()) {
                // Add CORP header to the 304 response if previously set to avoid being blocked by load checker due to COEP.
                auto crossOriginResourcePolicy = m_cacheEntryForValidation->response().httpHeaderField(HTTPHeaderName::CrossOriginResourcePolicy);
                if (!crossOriginResourcePolicy.isEmpty())
                    m_response.setHTTPHeaderField(HTTPHeaderName::CrossOriginResourcePolicy, crossOriginResourcePolicy);
                auto crossOriginEmbedderPolicy = m_cacheEntryForValidation->response().httpHeaderField(HTTPHeaderName::CrossOriginEmbedderPolicy);
                if (!crossOriginEmbedderPolicy.isEmpty())
                    m_response.setHTTPHeaderField(HTTPHeaderName::CrossOriginEmbedderPolicy, crossOriginEmbedderPolicy);
                m_cacheEntryForValidation = nullptr;
                m_requestForCacheEntryValidation = { };
            }
        } else {
            m_cacheEntryForValidation = nullptr;
            m_requestForCacheEntryValidation = { };
        }
    }
    // The final response's CSP may differ from the 103's, so drop preloads it disallows. Runs before
    // the revalidation bail-out below; on a 304 it's the merged entry that has the headers.
    if (m_hasReceivedEarlyHints) {
        if (CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID())) {
            const auto& finalResponse = m_cacheEntryForValidation ? m_cacheEntryForValidation->response() : m_response;
            auto contentSecurityPolicy = makeUnique<ContentSecurityPolicy>(URL { finalResponse.url() }, this, nullptr);
            contentSecurityPolicy->didReceiveHeaders(ContentSecurityPolicyResponseHeaders { finalResponse }, originalRequest().httpReferrer(), ContentSecurityPolicy::ReportParsingErrors::No);
            ResourceRequest partitionRequest { URL { finalResponse.url() } };
            partitionRequest.setFirstPartyForCookies(finalResponse.url());
            partitionRequest.setShouldBlockThirdPartyStorage(originalRequest().shouldBlockThirdPartyStorage());
            session->earlyHintsPreloadCache()->pruneForFinalResponse(globalFrameID(), partitionRequest.cachePartition(), *contentSecurityPolicy);
        }
    }

    if (m_cacheEntryForValidation)
        return completionHandler(PolicyAction::Use);

    auto error = m_networkLoadChecker->validateResponse(m_networkLoad ? m_networkLoad->currentRequest() : originalRequest(), m_response);
    if (!error.isNull()) {
        LOADER_RELEASE_LOG_ERROR("didReceiveResponse: NetworkLoadChecker::validateResponse returned an error (error.domain=%" PUBLIC_LOG_STRING ", error.code=%d)", error.domain(), error.errorCode());
        RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, error = WTF::move(error)] {
            if (protectedThis->m_networkLoad)
                protectedThis->didFailLoading(error);
        });
        return completionHandler(PolicyAction::Ignore);
    }
    if (RefPtr networkLoad = m_networkLoad; networkLoad && m_networkLoadChecker->timingAllowFailedFlag())
        networkLoad->setTimingAllowFailedFlag();

    initializeReportingEndpoints(m_response);

    checkLocalNetworkAccess(m_parameters.request, m_networkLoad ? m_networkLoad->currentRequest().url() : m_response.url(), m_response.ipAddressSpace(), [this, protectedThis = Ref { *this }, privateRelayed, resourceLoadInfo = WTF::move(resourceLoadInfo), completionHandler = WTF::move(completionHandler)](std::optional<ResourceError> localNetworkAccessError) mutable {
        if (localNetworkAccessError) {
            LOADER_RELEASE_LOG_ERROR("didReceiveResponse: Blocked by Local Network Access check");
            RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, error = WTF::move(*localNetworkAccessError)] {
                if (protectedThis->m_networkLoad)
                    protectedThis->didFailLoading(error);
            });
            return completionHandler(PolicyAction::Ignore);
        }
        continueDidReceiveResponseAfterLocalNetworkAccessCheck(privateRelayed, WTF::move(resourceLoadInfo), WTF::move(completionHandler));
    });
}

void NetworkResourceLoader::continueDidReceiveResponseAfterLocalNetworkAccessCheck(PrivateRelayed privateRelayed, ResourceLoadInfo&& resourceLoadInfo, ResponseCompletionHandler&& completionHandler)
{
    recordLocalNetworkAccessFrame(protect(connectionToWebProcess()), m_response);

    if (isMainResource() && shouldInterruptLoadForCSPFrameAncestorsOrXFrameOptions(m_response)) {
        LOADER_RELEASE_LOG_ERROR("didReceiveResponse: Interrupting main resource load due to CSP frame-ancestors or X-Frame-Options");
        auto response = sanitizeResponseIfPossible(ResourceResponse { m_response }, ResourceResponse::SanitizationType::CrossOriginSafe);
        send(Messages::WebResourceLoader::StopLoadingAfterXFrameOptionsOrContentSecurityPolicyDenied { response });
        return completionHandler(PolicyAction::Ignore);
    }

    // https://html.spec.whatwg.org/multipage/origin.html#check-a-global-object's-embedder-policy
    if (shouldInterruptWorkerLoadForCrossOriginEmbedderPolicy(m_response)) {
        LOADER_RELEASE_LOG_ERROR("didReceiveResponse: Interrupting worker load due to Cross-Origin-Opener-Policy");
        RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, url = m_response.url()] {
            if (protectedThis->m_networkLoad)
                protectedThis->didFailLoading(ResourceError { errorDomainWebKitInternal, 0, url, "Worker load was blocked by Cross-Origin-Embedder-Policy"_s, ResourceError::Type::AccessControl });
        });
        return completionHandler(PolicyAction::Ignore);
    }

    if (auto error = doCrossOriginOpenerHandlingOfResponse(m_response)) {
        LOADER_RELEASE_LOG_ERROR("didReceiveResponse: Interrupting load due to Cross-Origin-Opener-Policy");
        RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, error = WTF::move(*error)] {
            if (protectedThis->m_networkLoad)
                protectedThis->didFailLoading(error);
        });
        return completionHandler(PolicyAction::Ignore);
    }

    // https://fetch.spec.whatwg.org/#http-network-compression-dictionary-fetch
    // To be added with https://github.com/whatwg/fetch/pull/1854
    //
    // 15. If codings is null or does not contain `dcb` or `dcz`, then return response.
    // A load that was never eligible handed the network layer no dictionary, so it decoded nothing
    // and the codings have to be left alone for the consumer to reject.
    if (m_canUseCompressionDictionary && isCompressionDictionaryEncoded(m_response)) {
        // 16. If request's response tainting is "opaque", then return a network error.
        if (m_response.tainting() == ResourceResponse::Tainting::Opaque) {
            LOADER_RELEASE_LOG_ERROR("didReceiveResponse: Blocking load because a compression dictionary was used with an opaque response tainting.");
            RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, url = m_response.url()] {
                if (protectedThis->m_networkLoad)
                    protectedThis->didFailLoading(ResourceError { errorDomainWebKitInternal, 0, url, "Load was blocked because a compression dictionary was used with an opaque response tainting."_s, ResourceError::Type::AccessControl });
            });
            return completionHandler(PolicyAction::Ignore);
        }

        // 17-21. The network library was handed the hash and decodes the body itself, so there is no
        //        Available-Dictionary header on the request here to validate against.

        // 22. Delete `Content-Encoding` from response's header list.
        m_response.removeHTTPHeaderField(HTTPHeaderName::ContentEncoding);
    }

    if (!m_didSendResponse)
        addPendingClientSettings(protect(connectionToWebProcess()), m_response);

    processClearSiteDataHeader(m_response, [this, protectedThis = Ref { *this }, privateRelayed, resourceLoadInfo = WTF::move(resourceLoadInfo), completionHandler = WTF::move(completionHandler)] () mutable {
        if (protect(connectionToWebProcess())->compressionDictionaryEnabled())
            processUseAsDictionaryHeader(m_response);

        auto response = sanitizeResponseIfPossible(ResourceResponse { m_response }, ResourceResponse::SanitizationType::CrossOriginSafe);
        if (isSynchronous()) {
            LOADER_RELEASE_LOG("didReceiveResponse: Using response for synchronous load");
            m_synchronousLoadData->response = WTF::move(response);
            return completionHandler(PolicyAction::Use);
        }

        if (isCrossOriginPrefetch()) {
            LOADER_RELEASE_LOG("didReceiveResponse: Using response for cross-origin prefetch");
            if (response.httpHeaderField(HTTPHeaderName::Vary).contains("Cookie"_s)) {
                LOADER_RELEASE_LOG("didReceiveResponse: Canceling cross-origin prefetch for Vary: Cookie");
                abort();
                return completionHandler(PolicyAction::Ignore);
            }
            return completionHandler(PolicyAction::Use);
        }

        // We wait to receive message NetworkResourceLoader::ContinueDidReceiveResponse before continuing a load for
        // a main resource because the embedding client must decide whether to allow the load.
        bool willWaitForContinueDidReceiveResponse = isMainResource();
        LOADER_RELEASE_LOG("didReceiveResponse: Sending WebResourceLoader::DidReceiveResponse IPC (willWaitForContinueDidReceiveResponse=%d)", willWaitForContinueDidReceiveResponse);
        removeResolvedCNAMEChainIfNotNeeded(response);
        sendDidReceiveResponseWithPotentialProcessSwap(response, privateRelayed, willWaitForContinueDidReceiveResponse);

        if (shouldSendResourceLoadMessages())
            protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::NetworkProcessProxy::ResourceLoadDidReceiveResponse(webPageProxyID(), resourceLoadInfo, response), 0);

        if (willWaitForContinueDidReceiveResponse) {
            m_responseCompletionHandlers.append(WTF::move(completionHandler));
            return;
        }

        if (m_isKeptAlive) {
            LOADER_RELEASE_LOG("didReceiveResponse: Ignoring response because of keepalive option");
            return completionHandler(PolicyAction::Ignore);
        }

        LOADER_RELEASE_LOG("didReceiveResponse: Using response");
        completionHandler(PolicyAction::Use);
    });
}

bool NetworkResourceLoader::shouldConsiderProcessSwapForDocumentIsolationPolicy(const ResourceResponse& response) const
{
    // Prefetches are navigation requests too, but are not the response of their navigation.
    if (!m_parameters.navigationID || !isMainResource())
        return false;

    Ref connection = m_connection;
    auto preferences = connection->sharedPreferencesForWebProcessValue();
    if (!preferences.documentIsolationPolicyEnabled || !preferences.siteIsolationEnabled)
        return false;

    // Every process of a cross-origin isolated browsing context group is already isolated.
    auto crossOriginIsolation = connection->crossOriginIsolation();
    if (crossOriginIsolation == ProcessCrossOriginIsolation::BrowsingContextGroup)
        return false;

    auto& url = response.url();
    if (!url.protocolIsInHTTPFamilyOrBlob())
        return false;

    // These responses don't replace the document.
    if (response.httpStatusCode() == httpStatus204NoContent || response.httpStatusCode() == httpStatus205ResetContent)
        return false;

    // This ignores the top-level creation URL, which the UI process takes into account when it decides.
    auto isSecureContext = SecurityOrigin::create(url)->isPotentiallyTrustworthy() ? IsSecureContext::Yes : IsSecureContext::No;
    bool needsIsolation = obtainDocumentIsolationPolicy(response, isSecureContext, connection->credentiallessSupport()).value != DocumentIsolationPolicyValue::None;
    return needsIsolation != (crossOriginIsolation == ProcessCrossOriginIsolation::DocumentIsolationPolicy);
}

void NetworkResourceLoader::failWhileHandlingResponse(const ResourceError& error)
{
    // Empty the queues before failing so that the failure is not itself deferred, and answer the response handlers
    // only once the load is torn down so that a reentrant network callback cannot fail the load a second time.
    auto responseCompletionHandlers = std::exchange(m_responseCompletionHandlers, { });
#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    m_isProcessingResponse = false;
    cancelDeferredMessages();
#endif

    if (RefPtr task = WTF::move(m_serviceWorkerFetchTask))
        task->cancelFromClient();
    if (RefPtr networkLoad = m_networkLoad)
        networkLoad->cancel();

    didFailLoading(error);

    while (!responseCompletionHandlers.isEmpty())
        responseCompletionHandlers.takeFirst()(PolicyAction::Ignore);
}

void NetworkResourceLoader::sendDidReceiveResponseWithPotentialProcessSwap(const WebCore::ResourceResponse& response, PrivateRelayed privateRelayed, bool needsContinueDidReceiveResponseMessage)
{
    if (m_serviceWorkerTimingInfo)
        send(Messages::WebResourceLoader::SetServiceWorkerTimingInfo { *m_serviceWorkerTimingInfo }, coreIdentifier());

    Ref connection = m_connection;

    auto browsingContextGroupSwitchDecision = BrowsingContextGroupSwitchDecision::StayInGroup;
    bool shouldConsiderProcessSwapForEnhancedSecurity = false;
    bool shouldConsiderProcessSwapForDocumentIsolationPolicy = false;
    // Later responses, such as the parts of a multipart response, go to the process of the first.
    bool isFirstResponse = !std::exchange(m_didSendResponse, true);

    if (!connection->usesSingleWebProcess()) {
        browsingContextGroupSwitchDecision = toBrowsingContextGroupSwitchDecision(m_currentCoopEnforcementResult);
        shouldConsiderProcessSwapForEnhancedSecurity = browsingContextGroupSwitchDecision == BrowsingContextGroupSwitchDecision::StayInGroup
            && m_parameters.shouldConsiderEnhancedSecurityForInsecureResponse
            && m_parameters.navigationID
            && response.url().protocolIs("http"_s)
            && !WebCore::SecurityOrigin::isLocalHostOrLoopbackIPAddress(response.url().host());
        if (browsingContextGroupSwitchDecision == BrowsingContextGroupSwitchDecision::StayInGroup && !shouldConsiderProcessSwapForEnhancedSecurity && isFirstResponse)
            shouldConsiderProcessSwapForDocumentIsolationPolicy = this->shouldConsiderProcessSwapForDocumentIsolationPolicy(response);
    }

    if (!shouldConsiderProcessSwapForEnhancedSecurity && !shouldConsiderProcessSwapForDocumentIsolationPolicy && browsingContextGroupSwitchDecision == BrowsingContextGroupSwitchDecision::StayInGroup) {
        send(Messages::WebResourceLoader::DidReceiveResponse { response, privateRelayed, needsContinueDidReceiveResponseMessage, computeResponseMetrics(response) });
        return;
    }

    auto loader = connection->takeNetworkResourceLoader(coreIdentifier());
    if (!loader) {
        LOADER_RELEASE_LOG_FAULT("sendDidReceiveResponseWithPotentialProcessSwap: Failed to find loader with identifier %" PRIu64 ", m_isKeptAlive=%d, needsContinueDidReceiveResponseMessage=%d", coreIdentifier().toUInt64(), m_isKeptAlive, needsContinueDidReceiveResponseMessage);
        send(Messages::WebResourceLoader::DidReceiveResponse { response, privateRelayed, needsContinueDidReceiveResponseMessage, computeResponseMetrics(response) });
        return;
    }
    if (!m_parameters.navigationID) {
        LOADER_RELEASE_LOG_FAULT("sendDidReceiveResponseWithPotentialProcessSwap: Missing navigationID, loaderIdentifier %" PRIu64 ", m_isKeptAlive=%d, needsContinueDidReceiveResponseMessage=%d", coreIdentifier().toUInt64(), m_isKeptAlive, needsContinueDidReceiveResponseMessage);
        send(Messages::WebResourceLoader::DidReceiveResponse { response, privateRelayed, needsContinueDidReceiveResponseMessage, computeResponseMetrics(response) });
        return;
    }

    ASSERT(loader == this);
    auto existingNetworkResourceLoadIdentifierToResume = loader->identifier();
    auto responseMetrics = computeResponseMetrics(response);
    if (CheckedPtr session = connection->networkSession())
        session->addLoaderAwaitingWebProcessTransfer(loader.releaseNonNull());

    auto swapResultHandler = [existingNetworkResourceLoadIdentifierToResume, weakSession = WeakPtr { connection->networkSession() }, connection = protect(connection), response, privateRelayed, needsContinueDidReceiveResponseMessage, responseMetrics](NavigationResponseProcessSwapResult&& result) {
        CheckedPtr session = weakSession;
        if (!session)
            return;
        if (auto* destinationWebProcess = std::get_if<WebCore::ProcessIdentifier>(&result)) {
            // The UIProcess chose the destination WebContent process for this parked loader. Bind the
            // loader to it so only that process can claim it via ScheduleResourceLoad, and resolve any
            // claims that arrived before the destination was known.
            session->setParkedLoaderDestinationAndResolvePendingClaims(existingNetworkResourceLoadIdentifierToResume, *destinationWebProcess);
            return;
        }
        // The load continues in the original process or not at all. This is a trusted, in-NetworkProcess return-to-sender: the loader
        // goes back to the connection that parked it, so no ownership check is needed (and none is possible,
        // since the declined loader never had a destination recorded).
        RefPtr loader = session->takeParkedLoaderForOriginalProcess(existingNetworkResourceLoadIdentifierToResume);
        if (!loader)
            return;
        // The original process may have exited while the load was parked.
        if (!connection->connection().isValid()) {
            loader->abort();
            return;
        }
        auto loaderCoreIdentifier = loader->coreIdentifier();
        if (std::get<NavigationResponseWithoutProcessSwap>(result) == NavigationResponseWithoutProcessSwap::CancelLoad) {
            connection->adoptNetworkResourceLoader(loaderCoreIdentifier, *loader);
            loader->failWhileHandlingResponse(cancelledError(loader->parameters().request));
            return;
        }
        loader->send(Messages::WebResourceLoader::DidReceiveResponse { response, privateRelayed, needsContinueDidReceiveResponseMessage, responseMetrics }, loaderCoreIdentifier);
        connection->adoptNetworkResourceLoader(loaderCoreIdentifier, loader.releaseNonNull());
    };

    auto reason = shouldConsiderProcessSwapForDocumentIsolationPolicy ? NavigationResponseProcessSwapReason::DocumentIsolationPolicy : shouldConsiderProcessSwapForEnhancedSecurity ? NavigationResponseProcessSwapReason::EnhancedSecurity : NavigationResponseProcessSwapReason::COOP;

    // Propagating the original start time to a destination that fails the TAO check would leak cross-origin redirect timing.
    // https://fetch.spec.whatwg.org/#navigation-tao-check
    auto originalNavigationStartTime = m_networkLoadChecker->navigationTAOCheckPassed() ? m_parameters.originalNavigationStartTime : MonotonicTime { };

    NavigationResponseForProcessSwap responseForProcessSwap { response.url(), parseDocumentIsolationPolicy(response).value };
    protect(NetworkProcess::singleton().parentProcessConnection())->sendWithAsyncReply(Messages::NetworkProcessProxy::ConsiderProcessSwapForNavigationResponse(webPageProxyID(), *m_parameters.navigationID, browsingContextGroupSwitchDecision, reason, responseForProcessSwap, connection->webProcessIdentifier(), existingNetworkResourceLoadIdentifierToResume, originalNavigationStartTime), WTF::move(swapResultHandler));
}

void NetworkResourceLoader::didReceiveBuffer(const WebCore::FragmentedSharedBuffer& buffer)
{
#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    if (m_isProcessingResponse) {
        // The WebProcess has not validated the response this data belongs to yet (see didReceiveResponse()).
        if (m_deferredMessagesSize + buffer.size() > maximumDeferredMessagesSize) {
            failDueToExcessiveDeferredMessages();
            return;
        }
        m_deferredMessagesSize += buffer.size();
        m_deferredMessages.append(Ref { buffer });
        return;
    }
#endif

    if (!m_numBytesReceived)
        LOADER_RELEASE_LOG("didReceiveData: Started receiving data");
    m_numBytesReceived += buffer.size();

    ASSERT(!m_cacheEntryForValidation);

    if (m_bufferedDataForCache) {
        // Prevent memory growth in case of streaming data and limit size of entries in the cache.
        const size_t maximumCacheBufferSize = m_cache->capacity() / 8;
        if (m_bufferedDataForCache.size() + buffer.size() <= maximumCacheBufferSize)
            m_bufferedDataForCache.append(buffer);
        else
            m_bufferedDataForCache.reset();
    }
    if (isCrossOriginPrefetch())
        return;

    if (m_bufferedData) {
        m_bufferedData.append(buffer);
        startBufferingTimerIfNeeded();
        return;
    }
    sendBuffer(buffer);
}

void NetworkResourceLoader::didFinishLoading(const NetworkLoadMetrics& originalNetworkLoadMetrics)
{
#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    if (m_isProcessingResponse) {
        m_deferredMessages.append(originalNetworkLoadMetrics);
        return;
    }
#endif

    // https://fetch.spec.whatwg.org/#navigation-tao-check
    std::optional<NetworkLoadMetrics> navigationMetrics;
    if (parameters().options.mode == FetchOptions::Mode::Navigate && originalNetworkLoadMetrics.hasCrossOriginRedirect
        && !m_networkLoadChecker->navigationTAOCheckPassed()) {
        navigationMetrics = originalNetworkLoadMetrics;
        navigationMetrics->redirectCount = 0;
    }
    const NetworkLoadMetrics& networkLoadMetrics = navigationMetrics ? *navigationMetrics : originalNetworkLoadMetrics;

    ASSERT(networkLoadMetrics.failsTAOCheck == m_networkLoadChecker->timingAllowFailedFlag());

    LOADER_RELEASE_LOG("didFinishLoading: (numBytesReceived=%zd, hasCacheEntryForValidation=%d)", m_numBytesReceived, !!m_cacheEntryForValidation);

    // rdar://149080634: We can remove this when we finish investigating the logout issues.
    if (m_response.httpStatusCode() >= httpStatus400BadRequest && networkLoadMetrics.additionalNetworkLoadMetricsForWebInspector) {
        const auto& requestMetrics = networkLoadMetrics.additionalNetworkLoadMetricsForWebInspector;
        const auto& cookies = requestMetrics->requestHeaders.get(HTTPHeaderName::Cookie);
        LOADER_RELEASE_LOG_DEBUG("didFinishLoading: (httpStatusCode=%d, headerCount=%u, cookieHeaderLength=%u, cookieCount=%zu)", m_response.httpStatusCode(), requestMetrics->requestHeaders.size(), cookies.length(), cookies.split("; "_s).size());
    }

    Ref connection = m_connection;
    if (shouldCaptureExtraNetworkLoadMetrics())
        connection->addNetworkLoadInformationMetrics(coreIdentifier(), networkLoadMetrics);

    if (m_cacheEntryForValidation) {
        ASSERT(m_response.httpStatusCode() == httpStatus304NotModified);
        LOG(NetworkCache, "(NetworkProcess) revalidated");
        didRetrieveCacheEntry(WTF::move(m_cacheEntryForValidation));
        m_requestForCacheEntryValidation = { };
        return;
    }

#if !RELEASE_LOG_DISABLED
    if (shouldLogCookieInformation(connection, sessionID()))
        logCookieInformation();
#endif

    if (isSynchronous())
        sendReplyToSynchronousRequest(*m_synchronousLoadData, protect(m_bufferedData.buffer()).get(), networkLoadMetrics);
    else {
        if (!m_bufferedData.isEmpty()) {
            sendBuffer(*protect(m_bufferedData.buffer()));
        }
#if ENABLE(CONTENT_FILTERING)
        if (RefPtr contentFilter = m_contentFilter) {
            if (!contentFilter->continueAfterNotifyFinished(m_parameters.request.url()))
                return;
            contentFilter->stopFilteringMainResource();
        }
#endif

#if USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)
    sendDidFinishQuickLookResourceLoadMessage();
#endif
        send(Messages::WebResourceLoader::DidFinishResourceLoad(networkLoadMetrics));
    }

#if ENABLE(CONTENT_EXTENSIONS)
    if (networkLoadMetrics.responseBodyBytesReceived != std::numeric_limits<uint64_t>::max())
        updateBytesTransferredOverNetwork(networkLoadMetrics.responseBodyBytesReceived);
#endif

    tryStoreAsCacheEntry();

    if (shouldSendResourceLoadMessages()) {
        auto resourceLoadInfo = this->resourceLoadInfo();
#if ENABLE(WK_WEB_EXTENSIONS)
        resourceLoadInfo.remoteIPAddress = directConnectionIPAddressForWebExtensions(m_response);
#endif
        protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::NetworkProcessProxy::ResourceLoadDidCompleteWithError(webPageProxyID(), WTF::move(resourceLoadInfo), m_response, { }), 0);
    }

    // If this is done too early, we can receive the 2qwac response before the main frame main resource
    // actually commits with all the response IPC. Since it's low priority, do it here to avoid
    // slowing down the page load.
    if (isMainFrameLoad())
        checkForQualifiedServerTrust(m_response);

    cleanup(LoadResult::Success);
}

void NetworkResourceLoader::didFailLoading(const ResourceError& error)
{
#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    if (m_isProcessingResponse) {
        m_deferredMessages.append(error);
        return;
    }
#endif

    bool wasServiceWorkerLoad = false;
    wasServiceWorkerLoad = !!m_serviceWorkerFetchTask;
    LOADER_RELEASE_LOG_ERROR("didFailLoading: (wasServiceWorkerLoad=%d, isTimeout=%d, isCancellation=%d, isAccessControl=%d, errorCode=%d)", wasServiceWorkerLoad, error.isTimeout(), error.isCancellation(), error.isAccessControl(), error.errorCode());
    UNUSED_VARIABLE(wasServiceWorkerLoad);

    Ref connection = m_connection;
    if (shouldCaptureExtraNetworkLoadMetrics())
        connection->removeNetworkLoadInformation(coreIdentifier());

    ASSERT(!error.isNull());

    m_cacheEntryForValidation = nullptr;
    m_requestForCacheEntryValidation = { };

    if (isSynchronous()) {
        m_synchronousLoadData->error = error;
        sendReplyToSynchronousRequest(*m_synchronousLoadData, nullptr, { });
    } else if (RefPtr connection = messageSenderConnection()) {
        if (m_serviceWorkerFetchTask)
            connection->send(Messages::WebResourceLoader::DidFailServiceWorkerLoad(error), messageSenderDestinationID());
        else
            connection->send(Messages::WebResourceLoader::DidFailResourceLoad(error), messageSenderDestinationID());
    }

    if (shouldSendResourceLoadMessages()) {
        auto resourceLoadInfo = this->resourceLoadInfo();
#if ENABLE(WK_WEB_EXTENSIONS)
        resourceLoadInfo.remoteIPAddress = directConnectionIPAddressForWebExtensions(m_response);
#endif
        protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::ResourceLoadDidCompleteWithError(webPageProxyID(), WTF::move(resourceLoadInfo), { }, error), 0);
    }
#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    if (error.blockedKnownTracker()) {
        auto effectiveBlockedURL = error.failingURL();
        if (auto hostName = error.blockedTrackerHostName(); !hostName.isEmpty())
            effectiveBlockedURL.setHost(hostName);
        protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::DidBlockLoadToKnownTracker(webPageProxyID(), WTF::move(effectiveBlockedURL)), 0);
    }
#endif
    cleanup(LoadResult::Failure);
}

void NetworkResourceLoader::didBlockAuthenticationChallenge()
{
    LOADER_RELEASE_LOG("didBlockAuthenticationChallenge:");
    send(Messages::WebResourceLoader::DidBlockAuthenticationChallenge());
}

void NetworkResourceLoader::didReceiveChallenge(const AuthenticationChallenge& challenge)
{
    if (shouldSendResourceLoadMessages())
        protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::NetworkProcessProxy::ResourceLoadDidReceiveChallenge(webPageProxyID(), resourceLoadInfo(), challenge), 0);
}

std::optional<Seconds> NetworkResourceLoader::validateCacheEntryForMaxAgeCapValidation(const ResourceRequest& request, const ResourceRequest& redirectRequest, const ResourceResponse& redirectResponse)
{
    bool existingCacheEntryMatchesNewResponse = false;
    if (m_cacheEntryForMaxAgeCapValidation) {
        ASSERT(redirectResponse.source() == ResourceResponse::Source::Network);
        ASSERT(redirectResponse.isRedirection());
        if (redirectResponse.httpHeaderField(WebCore::HTTPHeaderName::Location) == m_cacheEntryForMaxAgeCapValidation->response().httpHeaderField(WebCore::HTTPHeaderName::Location))
            existingCacheEntryMatchesNewResponse = true;

        protect(m_cache)->remove(m_cacheEntryForMaxAgeCapValidation->key());
        m_cacheEntryForMaxAgeCapValidation = nullptr;
    }
    
    if (!existingCacheEntryMatchesNewResponse) {
        if (CheckedPtr networkStorageSession = protect(NetworkProcess::singleton())->storageSession(sessionID()))
            return networkStorageSession->maxAgeCacheCap(request, NetworkSession::isRequestToKnownCrossSiteTracker(request));
    }
    return std::nullopt;
}

void NetworkResourceLoader::willSendRedirectedRequest(ResourceRequest&& request, ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    willSendRedirectedRequestInternal(WTF::move(request), WTF::move(redirectRequest), WTF::move(redirectResponse), IsFromServiceWorker::No, WTF::move(completionHandler));
}

void NetworkResourceLoader::willSendServiceWorkerRedirectedRequest(ResourceRequest&& request, ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse)
{
    willSendRedirectedRequestInternal(WTF::move(request), WTF::move(redirectRequest), WTF::move(redirectResponse), IsFromServiceWorker::Yes, [] (auto) { });
}

void NetworkResourceLoader::willSendRedirectedRequestInternal(ResourceRequest&& request, ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse, IsFromServiceWorker isFromServiceWorker, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    LOADER_RELEASE_LOG("willSendRedirectedRequest:");
    ++m_redirectCount;
    m_redirectResponse = redirectResponse;
    if (!m_firstResponseURL.isValid())
        m_firstResponseURL = redirectResponse.url();

    // A cross-origin redirect discards early hints preloads and restarts processing, per
    // https://html.spec.whatwg.org/multipage/browsing-the-web.html#create-navigation-params-by-fetching
    // (step 21.1.3 nulls commitEarlyHints; step 21.5.1 reprocesses the new origin's hints).
    if (isMainFrameLoad() && !protocolHostAndPortAreEqual(request.url(), redirectRequest.url())) {
        m_hasReceivedEarlyHints = false;
        if (CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID()))
            session->earlyHintsPreloadCache()->clear(globalFrameID());
    }

#if ENABLE(CONTENT_FILTERING)
    if (m_contentFilter) {
        auto redirectResponseForContentFilter = redirectResponse;
        protect(m_contentFilter)->continueAfterWillSendRequest(WTF::move(redirectRequest), redirectResponseForContentFilter, [this, protectedThis = Ref { *this }, request = WTF::move(request), redirectResponse = WTF::move(redirectResponse), isFromServiceWorker, completionHandler = WTF::move(completionHandler)](ResourceRequest&& filteredRequest) mutable {
            if (filteredRequest.isNull()) {
                if (RefPtr networkLoad = std::exchange(m_networkLoad, nullptr))
                    networkLoad->clearClient();
                return completionHandler({ });
            }
            continueWillSendRedirectedRequestAfterContentFiltering(WTF::move(request), WTF::move(filteredRequest), WTF::move(redirectResponse), isFromServiceWorker, WTF::move(completionHandler));
        });
        return;
    }
#endif
    continueWillSendRedirectedRequestAfterContentFiltering(WTF::move(request), WTF::move(redirectRequest), WTF::move(redirectResponse), isFromServiceWorker, WTF::move(completionHandler));
}

void NetworkResourceLoader::continueWillSendRedirectedRequestAfterContentFiltering(ResourceRequest&& request, ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse, IsFromServiceWorker isFromServiceWorker, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    // A redirect never reaches didReceiveResponse, so this hop needs its own check, judged against the
    // connection that served the 302 rather than the one the request started on.
    checkLocalNetworkAccess(redirectRequest, redirectRequest.url(), redirectResponse.ipAddressSpace(), [this, protectedThis = Ref { *this }, request = WTF::move(request), redirectRequest = WTF::move(redirectRequest), redirectResponse = WTF::move(redirectResponse), isFromServiceWorker, completionHandler = WTF::move(completionHandler)](std::optional<ResourceError> localNetworkAccessError) mutable {
        if (localNetworkAccessError) {
            LOADER_RELEASE_LOG_ERROR("willSendRedirectedRequest: Blocked by Local Network Access check");
            didFailLoading(*localNetworkAccessError);
            return completionHandler({ });
        }
        continueWillSendRedirectedRequestAfterLocalNetworkAccessCheck(WTF::move(request), WTF::move(redirectRequest), WTF::move(redirectResponse), isFromServiceWorker, WTF::move(completionHandler));
    });
}

void NetworkResourceLoader::continueWillSendRedirectedRequestAfterLocalNetworkAccessCheck(ResourceRequest&& request, ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse, IsFromServiceWorker isFromServiceWorker, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    std::optional<WebCore::PCM::AttributionTriggerData> privateClickMeasurementAttributionTriggerData;
    if (auto result = WebCore::PrivateClickMeasurement::parseAttributionRequest(redirectRequest.url())) {
        privateClickMeasurementAttributionTriggerData = result.value();
        if (privateClickMeasurementAttributionTriggerData)
            privateClickMeasurementAttributionTriggerData->destinationSite = WebCore::RegistrableDomain { request.firstPartyForCookies() };
    } else if (!result.error().isEmpty())
        addConsoleMessage(MessageSource::PrivateClickMeasurement, MessageLevel::Error, result.error());

    if (isFromServiceWorker == IsFromServiceWorker::No) {
        auto maxAgeCap = validateCacheEntryForMaxAgeCapValidation(request, redirectRequest, redirectResponse);
        if (redirectResponse.source() == ResourceResponse::Source::Network && canUseCachedRedirect(request))
            protect(m_cache)->storeRedirect(request, storedCredentialsPolicy(), redirectResponse, redirectRequest, maxAgeCap);
    }

    if (auto error = doCrossOriginOpenerHandlingOfResponse(redirectResponse)) {
        didFailLoading(*error);
        return completionHandler({ });
    }

    if (auto authorization = request.httpHeaderField(WebCore::HTTPHeaderName::Authorization); !authorization.isNull()
#if PLATFORM(COCOA)
        && linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::AuthorizationHeaderOnSameOriginRedirects)
#endif
        && protocolHostAndPortAreEqual(request.url(), redirectRequest.url())) {
        redirectRequest.setHTTPHeaderField(WebCore::HTTPHeaderName::Authorization, authorization);
    }

    if (request.wasSchemeOptimisticallyUpgraded()) {
        LOADER_RELEASE_LOG("willSendRedirectedRequest: Resetting request timeout to the default value after redirect");

        redirectRequest.resetTimeoutInterval();
    }

    if (privateClickMeasurementAttributionTriggerData)
        m_networkLoadChecker->enableContentExtensionsCheck();
    m_networkLoadChecker->storeRedirectionIfNeeded(request, redirectResponse);

    LOADER_RELEASE_LOG("willSendRedirectedRequest: Checking redirect using NetworkLoadChecker");
    auto continueAfterRedirectionCheck = [
        this,
        protectedThis = Ref { *this },
        storedCredentialsPolicy = m_networkLoadChecker->storedCredentialsPolicy(),
        privateClickMeasurementAttributionTriggerData = WTF::move(privateClickMeasurementAttributionTriggerData),
        completionHandler = WTF::move(completionHandler)
    ] (auto&& result) mutable {
        if (!result.has_value()) {
            if (result.error().isCancellation()) {
                LOADER_RELEASE_LOG("willSendRedirectedRequest: NetworkLoadChecker::checkRedirection returned with a cancellation");
                return completionHandler({ });
            }

            LOADER_RELEASE_LOG_ERROR("willSendRedirectedRequest: NetworkLoadChecker::checkRedirection returned an error");
            this->didFailLoading(result.error());
            return completionHandler({ });
        }

        if (RefPtr networkLoad = m_networkLoad; networkLoad && m_networkLoadChecker->timingAllowFailedFlag())
            networkLoad->setTimingAllowFailedFlag();

        LOADER_RELEASE_LOG("willSendRedirectedRequest: NetworkLoadChecker::checkRedirection is done");
        if (m_parameters.options.redirect == FetchOptions::Redirect::Manual) {
            this->didFinishWithRedirectResponse(WTF::move(result->request), WTF::move(result->redirectRequest), WTF::move(result->redirectResponse));
            return completionHandler({ });
        }

        if (this->isSynchronous()) {
            if (storedCredentialsPolicy != m_networkLoadChecker->storedCredentialsPolicy()) {
                // We need to restart the load to update the session according the new credential policy.
                LOADER_RELEASE_LOG("willSendRedirectedRequest: Restarting network load due to credential policy change for synchronous load");
                this->restartNetworkLoad(WTF::move(result->redirectRequest), WTF::move(completionHandler));
                return;
            }

            // We do not support prompting for credentials for synchronous loads. If we ever change this policy then
            // we need to take care to prompt if and only if request and redirectRequest are not mixed content.
            this->continueWillSendRequest(WTF::move(result->redirectRequest), false, WTF::move(completionHandler));
            return;
        }

        m_shouldRestartLoad = storedCredentialsPolicy != m_networkLoadChecker->storedCredentialsPolicy();
        this->continueWillSendRedirectedRequest(WTF::move(result->request), WTF::move(result->redirectRequest), WTF::move(result->redirectResponse), WTF::move(privateClickMeasurementAttributionTriggerData), WTF::move(completionHandler));
    };
    m_networkLoadChecker->checkRedirection(WTF::move(request), WTF::move(redirectRequest), WTF::move(redirectResponse), this, WTF::move(continueAfterRedirectionCheck));
}

void NetworkResourceLoader::continueWillSendRedirectedRequest(ResourceRequest&& request, ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse, std::optional<WebCore::PCM::AttributionTriggerData>&& privateClickMeasurementAttributionTriggerData, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    redirectRequest.setIsAppInitiated(request.isAppInitiated());

    LOADER_RELEASE_LOG("continueWillSendRedirectedRequest: (m_isKeptAlive=%d, hasAdClickConversion=%d)", m_isKeptAlive, !!privateClickMeasurementAttributionTriggerData);
    ASSERT(!isSynchronous());

    if (privateClickMeasurementAttributionTriggerData) {
        if (CheckedPtr networkSession = protect(NetworkProcess::singleton())->networkSession(sessionID())) {
            RefPtr networkLoad = m_networkLoad;
            auto attributedBundleIdentifier = networkLoad ? networkLoad->attributedBundleIdentifier(webPageProxyID()) : String();
            networkSession->handlePrivateClickMeasurementConversion(WTF::move(*privateClickMeasurementAttributionTriggerData), request.url(), redirectRequest, WTF::move(attributedBundleIdentifier));
        }
    }

    if (m_isKeptAlive) {
        continueWillSendRequest(WTF::move(redirectRequest), false, WTF::move(completionHandler));
        return;
    }

    // We send the request body separately because the ResourceRequest body normally does not get encoded when sent over IPC, as an optimization.
    // However, we really need the body here because a redirect cross-site may cause a process-swap and the request to start again in a new WebContent process.
    sendWithAsyncReply(Messages::WebResourceLoader::WillSendRequest(redirectRequest, IPC::FormDataReference { redirectRequest.httpBody() }, sanitizeResponseIfPossible(WTF::move(redirectResponse), ResourceResponse::SanitizationType::Redirection)), [weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler), firstPartyForCookiesFromRedirectRequest = redirectRequest.firstPartyForCookies()] (ResourceRequest&& newRequest, bool isAllowedToAskUserForCredentials) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completionHandler({ });

        Ref connection = protectedThis->m_connection;
        if (!connection->connection().isValid())
            return completionHandler({ });

        if (newRequest.isNull())
            return completionHandler({ });

        if (newRequest.firstPartyForCookies() != firstPartyForCookiesFromRedirectRequest) {
            MESSAGE_CHECK_COMPLETION_BASE(NetworkProcess::singleton().allowsFirstPartyForCookies(connection->webProcessIdentifier(), newRequest.firstPartyForCookies()), connection->connection(), completionHandler({ }));

            if (RegistrableDomain { newRequest.firstPartyForCookies() } != RegistrableDomain { firstPartyForCookiesFromRedirectRequest })
                protectedThis->m_shouldRestartLoad = true;
        }

        protectedThis->continueWillSendRequest(WTF::move(newRequest), isAllowedToAskUserForCredentials, WTF::move(completionHandler));
    });
}

void NetworkResourceLoader::didFinishWithRedirectResponse(WebCore::ResourceRequest&& request, WebCore::ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse)
{
    LOADER_RELEASE_LOG("didFinishWithRedirectResponse:");
    redirectResponse.setType(ResourceResponse::Type::Opaqueredirect);
    if (!isCrossOriginPrefetch())
        didReceiveResponse(WTF::move(redirectResponse), PrivateRelayed::No, [] (auto) { });
    else if (CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID()))
        session->prefetchCache().storeRedirect(request.url(), WTF::move(redirectResponse), WTF::move(redirectRequest));

    WebCore::NetworkLoadMetrics networkLoadMetrics;
    networkLoadMetrics.markComplete();
    networkLoadMetrics.responseBodyBytesReceived = 0;
    networkLoadMetrics.responseBodyDecodedSize = 0;

    if (m_serviceWorkerFetchTask)
        networkLoadMetrics.fetchStart = m_serviceWorkerFetchTask->startTime();
    send(Messages::WebResourceLoader::DidFinishResourceLoad { networkLoadMetrics });

    cleanup(LoadResult::Success);
}

static bool shouldSanitizeResponse(const NetworkProcess& process, std::optional<PageIdentifier> pageIdentifier, const FetchOptions& options, const URL& url)
{
    if (!pageIdentifier || options.destination != FetchOptions::Destination::EmptyString || options.mode != FetchOptions::Mode::NoCors)
        return true;
    return !process.shouldDisableCORSForRequestTo(*pageIdentifier, url);
}

void NetworkResourceLoader::setResolvedCNAMEChainIfNeeded(ResourceResponse& response) const
{
    if (m_parameters.options.destination != FetchOptions::Destination::Script)
        return;

    if (CheckedPtr session = protect(connectionToWebProcess())->networkSession()) {
        if (auto chain = session->resolvedCNAMEChainForTesting(response.url().host().toString())) {
            response.setResolvedCNAMEChain(WTF::move(*chain));
            return;
        }
    }

    if (RefPtr networkLoad = m_networkLoad)
        response.setResolvedCNAMEChain(networkLoad->resolvedCNAMEChain());
}

void NetworkResourceLoader::removeResolvedCNAMEChainIfNotNeeded(ResourceResponse& response) const
{
    if (response.resolvedCNAMEChain().isEmpty())
        return;

    if (m_parameters.options.destination == FetchOptions::Destination::Script && m_parameters.advancedPrivacyProtections.contains(AdvancedPrivacyProtections::ScriptTrackingPrivacy))
        return;

    response.setResolvedCNAMEChain({ });
}

ResourceResponse NetworkResourceLoader::sanitizeResponseIfPossible(ResourceResponse&& response, ResourceResponse::SanitizationType type)
{
    if (shouldSanitizeResponse(Ref { NetworkProcess::singleton() }.get(), pageID(), parameters().options, originalRequest().url()))
        response.sanitizeHTTPHeaderFields(type);

    return WTF::move(response);
}

void NetworkResourceLoader::restartNetworkLoad(WebCore::ResourceRequest&& newRequest, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    LOADER_RELEASE_LOG("restartNetworkLoad: (hasNetworkLoad=%d)", !!m_networkLoad);

    // After a cached redirect, no network load has started yet.
    auto load = std::exchange(m_isWaitingContinueWillSendRequestForCachedRedirect, false) ? FirstLoad::Yes : FirstLoad::No;

    if (RefPtr networkLoad = m_networkLoad) {
        LOADER_RELEASE_LOG("restartNetworkLoad: Cancelling existing network load so we can restart the load.");
        networkLoad->cancel();
        networkLoad->clearClient();
        m_networkLoad = nullptr;
    }

    completionHandler({ });

    if (!newRequest.isEmpty())
        startNetworkLoad(WTF::move(newRequest), load);
}

NODELETE static bool shouldTryToMatchRegistrationOnRedirection(const FetchOptions& options, bool isServiceWorkerLoaded)
{
    if (options.mode == FetchOptions::Mode::Navigate)
        return true;
    return isServiceWorkerLoaded && (options.destination == FetchOptions::Destination::Worker || options.destination == FetchOptions::Destination::Sharedworker);
}

void NetworkResourceLoader::continueWillSendRequest(ResourceRequest&& newRequest, bool isAllowedToAskUserForCredentials, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    LOADER_RELEASE_LOG("continueWillSendRequest: (isAllowedToAskUserForCredentials=%d)", isAllowedToAskUserForCredentials);

    // If there is a match in the network cache, we need to reuse the original cache policy and partition.
    // This must happen before any branch below that may store a redirect in the disk cache, otherwise a
    // compromised WebContent process could poison the cache for an arbitrary partition.
    newRequest.setCachePolicy(originalRequest().cachePolicy());
    newRequest.setShouldBlockThirdPartyStorage(originalRequest().shouldBlockThirdPartyStorage());

    if (m_redirectionForCurrentNavigation) {
        LOADER_RELEASE_LOG("continueWillSendRequest: using stored redirect response");
        auto redirection = std::exchange(m_redirectionForCurrentNavigation, { });
        auto redirectRequest = newRequest.redirectedRequest(*redirection, parameters().shouldClearReferrerOnHTTPSToHTTPRedirect);
        m_shouldRestartLoad = true;
        willSendRedirectedRequest(WTF::move(newRequest), WTF::move(redirectRequest), WTF::move(*redirection), WTF::move(completionHandler));
        return;
    }

    if (shouldTryToMatchRegistrationOnRedirection(parameters().options, !!m_serviceWorkerFetchTask)) {
        auto topOrigin = parameters().topOriginForServiceWorkers(newRequest);
        if (CheckedPtr session = protect(connectionToWebProcess())->networkSession()) {
            if (RefPtr server = session->swServer(); server && !server->isImportCompletedForOrigin(topOrigin)) {
                server->importRegistrationsForOrigin(topOrigin, [this, protectedThis = Ref { *this }, newRequest = WTF::move(newRequest), isAllowedToAskUserForCredentials, completionHandler = WTF::move(completionHandler)]() mutable {
                    if (m_isDone) {
                        LOADER_RELEASE_LOG("continueWillSendRequest: Load was cleaned up while importing registrations");
                        return completionHandler({ });
                    }
                    continueWillSendRequest(WTF::move(newRequest), isAllowedToAskUserForCredentials, WTF::move(completionHandler));
                });
                return;
            }
        }
        m_serviceWorkerRegistration = { };
        m_serviceWorkerTimingInfo = { };
        setWorkerStart({ });
        if (auto serviceWorkerFetchTask = protect(connectionToWebProcess())->createFetchTask(*this, newRequest)) {
            LOADER_RELEASE_LOG("continueWillSendRequest: Created a ServiceWorkerFetchTask to handle the redirect (fetchIdentifier=%" PRIu64 ")", serviceWorkerFetchTask->fetchIdentifier().toUInt64());
            if (RefPtr networkLoad = std::exchange(m_networkLoad, nullptr))
                networkLoad->clearClient();
            if (RefPtr previousTask = std::exchange(m_serviceWorkerFetchTask, WTF::move(serviceWorkerFetchTask)))
                previousTask->cancelFromClient();
            return completionHandler({ });
        }
        LOADER_RELEASE_LOG("continueWillSendRequest: Navigation is not using service workers");
        if (auto previousTask = std::exchange(m_serviceWorkerFetchTask, { })) {
            previousTask->cancelFromClient();
            m_shouldRestartLoad = true;
        }
    }
    if (m_serviceWorkerFetchTask) {
        LOADER_RELEASE_LOG("continueWillSendRequest: Continuing fetch task with redirect (fetchIdentifier=%" PRIu64 ")", m_serviceWorkerFetchTask->fetchIdentifier().toUInt64());
        protect(m_serviceWorkerFetchTask)->continueFetchTaskWith(WTF::move(newRequest));
        return completionHandler({ });
    }

    if (m_shouldRestartLoad) {
        m_shouldRestartLoad = false;

        if (RefPtr networkLoad = m_networkLoad)
            networkLoad->updateRequestAfterRedirection(newRequest);

        LOADER_RELEASE_LOG("continueWillSendRequest: Restarting network load");
        restartNetworkLoad(WTF::move(newRequest), WTF::move(completionHandler));
        return;
    }

    // FIXME: We should be doing this check when receiving the redirection and not allow about protocol as per fetch spec.
    if (!newRequest.url().protocolIsInHTTPFamily() && !newRequest.url().protocolIsAbout() && m_redirectCount) {
        LOADER_RELEASE_LOG_ERROR("continueWillSendRequest: Failing load because it redirected to a scheme that is not HTTP(S)");
        didFailLoading(ResourceError { String { }, 0, newRequest.url(), "Redirection to URL with a scheme that is not HTTP(S)"_s, ResourceError::Type::AccessControl });
        return completionHandler({ });
    }

    m_isAllowedToAskUserForCredentials = isAllowedToAskUserForCredentials;

    if (m_isWaitingContinueWillSendRequestForCachedRedirect) {
        m_isWaitingContinueWillSendRequestForCachedRedirect = false;

        LOG(NetworkCache, "(NetworkProcess) Retrieving cached redirect");
        LOADER_RELEASE_LOG("continueWillSendRequest: m_isWaitingContinueWillSendRequestForCachedRedirect was set");

        if (canUseCachedRedirect(newRequest))
            retrieveCacheEntry(newRequest);
        else
            startNetworkLoad(WTF::move(newRequest), FirstLoad::Yes);
        return completionHandler({ });
    }

    if (m_networkLoad) {
        LOADER_RELEASE_LOG("continueWillSendRequest: Telling NetworkLoad to proceed with the redirect");

        if (shouldSendResourceLoadMessages() && !newRequest.isNull()) {
            auto resourceLoadInfo = this->resourceLoadInfo();
#if ENABLE(WK_WEB_EXTENSIONS)
            resourceLoadInfo.remoteIPAddress = directConnectionIPAddressForWebExtensions(m_redirectResponse);
#endif
            protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::NetworkProcessProxy::ResourceLoadDidPerformHTTPRedirection(webPageProxyID(), WTF::move(resourceLoadInfo), m_redirectResponse, newRequest), 0);
        }

        completionHandler(WTF::move(newRequest));
    } else
        completionHandler({ });
}

void NetworkResourceLoader::continueDidReceiveResponse()
{
    LOADER_RELEASE_LOG("continueDidReceiveResponse: (hasCacheEntryWaitingForContinueDidReceiveResponse=%d, pendingResponseCompletionHandlers=%zu)", !!m_cacheEntryWaitingForContinueDidReceiveResponse, m_responseCompletionHandlers.size());
    if (m_serviceWorkerFetchTask) {
        LOADER_RELEASE_LOG("continueDidReceiveResponse: continuing with ServiceWorkerFetchTask (fetchIdentifier=%" PRIu64 ")", m_serviceWorkerFetchTask->fetchIdentifier().toUInt64());
        protect(m_serviceWorkerFetchTask)->continueDidReceiveFetchResponse();
        return;
    }

    if (m_cacheEntryWaitingForContinueDidReceiveResponse) {
        sendResultForCacheEntry(WTF::move(m_cacheEntryWaitingForContinueDidReceiveResponse));
        cleanup(LoadResult::Success);
        return;
    }

    if (!m_responseCompletionHandlers.isEmpty())
        m_responseCompletionHandlers.takeFirst()(PolicyAction::Use);

#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)
    // Answering the handler above runs the wrapper installed by didReceiveResponse(), which releases the pipeline and
    // delivers what arrived while we waited. Cover the case where there was no handler left to answer.
    deliverDeferredMessages();
#endif
}

#if HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)

// Called once the response being processed is resolved, so whatever arrived while it was outstanding can be delivered,
// up to the next response (which will again claim the pipeline and wait for its own ContinueDidReceiveResponse).
void NetworkResourceLoader::responseProcessingCompleted(PolicyAction policyAction)
{
    m_isProcessingResponse = false;

    // Anything queued behind a response that was not accepted belongs to a part the WebProcess must never see: the
    // response was blocked (CSP frame-ancestors, X-Frame-Options, COOP/COEP, content filtering) or the load is being
    // abandoned, and no DidReceiveResponse was sent for it. Delivering its body would hand WebContent the bytes of a
    // blocked part, and WebResourceLoader would get DidReceiveData with no preceding DidReceiveResponse.
    if (policyAction != PolicyAction::Use) {
        LOADER_RELEASE_LOG("responseProcessingCompleted: Dropping deferred messages, response was not accepted (deferredMessageCount=%zu)", m_deferredMessages.size());
        cancelDeferredMessages();
        return;
    }

    deliverDeferredMessages();
}

void NetworkResourceLoader::deliverDeferredMessages()
{
    while (!m_isProcessingResponse && !m_deferredMessages.isEmpty()) {
        WTF::switchOn(m_deferredMessages.takeFirst(),
            [&](DeferredResponse&& deferredResponse) {
                didReceiveResponse(WTF::move(deferredResponse.response), deferredResponse.privateRelayed, WTF::move(deferredResponse.completionHandler));
            }, [&](Ref<const WebCore::FragmentedSharedBuffer>&& bufferMoveIn) {
                const Ref buffer = WTF::move(bufferMoveIn);
                m_deferredMessagesSize -= buffer->size();
                didReceiveBuffer(buffer.get());
            }, [&](WebCore::NetworkLoadMetrics&& metrics) {
                didFinishLoading(metrics);
            }, [&](WebCore::ResourceError&& error) {
                didFailLoading(error);
            });
    }
}

void NetworkResourceLoader::cancelDeferredMessages()
{
    auto deferredMessages = std::exchange(m_deferredMessages, { });
    m_deferredMessagesSize = 0;
    for (auto& message : deferredMessages) {
        WTF::switchOn(message,
            [](DeferredResponse& deferredResponse) { deferredResponse.completionHandler(PolicyAction::Ignore); },
            [](auto&) { });
    }
}

void NetworkResourceLoader::failDueToExcessiveDeferredMessages()
{
    LOADER_RELEASE_LOG_ERROR("failDueToExcessiveDeferredMessages: Cancelling load, too much deferred while waiting for ContinueDidReceiveResponse (deferredMessageCount=%zu, deferredMessagesSize=%zu)", m_deferredMessages.size(), m_deferredMessagesSize);
    failWhileHandlingResponse(ResourceError { errorDomainWebKitInternal, 0, m_parameters.request.url(), "Too much data buffered while waiting for the previous multipart part to be handled"_s, ResourceError::Type::General });
}

#endif // HAVE(BROKEN_MULTIPART_RESPONSE_FLOW_CONTROL)

void NetworkResourceLoader::pendingStreamAppendData(IPC::SharedBufferReference&& chunk)
{
    ASSERT(m_pendingStreamState);
    if (!m_pendingStreamState)
        return;
    RefPtr buffer = chunk.unsafeBuffer();
    if (!buffer)
        return;
    m_pendingStreamState->appendData(buffer.releaseNonNull());
}

void NetworkResourceLoader::pendingStreamEnd()
{
    ASSERT(m_pendingStreamState);
    if (m_pendingStreamState)
        m_pendingStreamState->endStream();
}

void NetworkResourceLoader::pendingStreamError()
{
    ASSERT(m_pendingStreamState);
    if (m_pendingStreamState)
        m_pendingStreamState->errorStream(-1);
}

void NetworkResourceLoader::didSendData(uint64_t bytesSent, uint64_t totalBytesToBeSent)
{
    if (!isSynchronous())
        send(Messages::WebResourceLoader::DidSendData(bytesSent, totalBytesToBeSent));
}

void NetworkResourceLoader::startBufferingTimerIfNeeded()
{
    if (isSynchronous())
        return;
    if (m_bufferingTimer.isActive())
        return;
    m_bufferingTimer.startOneShot(m_parameters.maximumBufferingTime);
}

void NetworkResourceLoader::bufferingTimerFired()
{
    ASSERT(m_bufferedData);
    ASSERT(m_networkLoad);

    if (m_bufferedData.isEmpty())
        return;

#if ENABLE(CONTENT_FILTERING)
    auto sharedBuffer = m_bufferedData.takeBufferAsContiguous();
    bool shouldFilter = m_contentFilter && !protect(m_contentFilter)->continueAfterDataReceived(sharedBuffer);
    if (!shouldFilter)
        sendDidReceiveDataMessage(sharedBuffer);
#else
    sendDidReceiveDataMessage(m_bufferedData.takeBufferAsContiguous());
#endif
    m_bufferedData.empty();
}

void NetworkResourceLoader::sendBuffer(const FragmentedSharedBuffer& buffer)
{
    ASSERT(!isSynchronous());

#if ENABLE(CONTENT_FILTERING)
    if (m_contentFilter && !protect(m_contentFilter)->continueAfterDataReceived(buffer.makeContiguous()))
        return;
#endif

    sendDidReceiveDataMessage(buffer);
}

void NetworkResourceLoader::tryStoreAsCacheEntry()
{
    if (!canUseCache(m_networkLoad->currentRequest())) {
        LOADER_RELEASE_LOG("tryStoreAsCacheEntry: Not storing cache entry because request is not eligible");
        return;
    }
    if (!m_bufferedDataForCache) {
        LOADER_RELEASE_LOG("tryStoreAsCacheEntry: Not storing cache entry because m_bufferedDataForCache is null");
        return;
    }

    if (isCrossOriginPrefetch()) {
        if (CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID())) {
            LOADER_RELEASE_LOG("tryStoreAsCacheEntry: Storing entry in prefetch cache");
            session->prefetchCache().store(m_networkLoad->currentRequest().url(), WTF::move(m_response), m_privateRelayed, m_bufferedDataForCache.takeBuffer());
        }
        return;
    }

    storeCompressionDictionaryIfNeeded(m_response, m_bufferedDataForCache.copyBuffer());

    LOADER_RELEASE_LOG("tryStoreAsCacheEntry: Storing entry in HTTP disk cache");
    protect(m_cache)->store(m_networkLoad->currentRequest(), storedCredentialsPolicy(), m_response, m_privateRelayed, m_bufferedDataForCache.takeBuffer(), [loader = Ref { *this }](auto&& mappedBody) mutable {
#if ENABLE(SHAREABLE_RESOURCE)
        if (!mappedBody.shareableResourceHandle)
            return;
        LOG(NetworkCache, "(NetworkProcess) sending DidCacheResource");
        loader->send(Messages::NetworkProcessConnection::DidCacheResource(loader->originalRequest(), WTF::move(*mappedBody.shareableResourceHandle)));
#endif
    });
}

void NetworkResourceLoader::didReceiveMainResourceResponse(const WebCore::ResourceResponse& response)
{
    LOADER_RELEASE_LOG("didReceiveMainResourceResponse:");
    if (CheckedPtr speculativeLoadManager = m_cache ? m_cache->speculativeLoadManager() : nullptr)
        speculativeLoadManager->registerMainResourceLoadResponse(globalFrameID(), originalRequest(), response);
    if (auto& certificateInfo = response.certificateInfo(); certificateInfo && !certificateInfo->isEmpty())
        protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::WebFrameProxyFromNetworkProcess::ReceivedMainResourceResponseWithCertificateInfo(response.url().hostAndPort(), *certificateInfo), frameID());
}

void NetworkResourceLoader::checkForQualifiedServerTrust(const WebCore::ResourceResponse& response)
{
    CheckedPtr session = protect(NetworkProcess::singleton())->networkSession(sessionID());
    if (!session)
        return;

    if (!response.url().protocolIs("https"_s))
        return;

    auto headerValue = response.httpHeaderField(HTTPHeaderName::Link);
    if (headerValue.isEmpty())
        return;

    auto tlsCertificates = response.certificateInfo();
    if (!tlsCertificates)
        return;

    LinkHeaderSet headerSet(headerValue);
    for (const auto& header : headerSet) {
        if (!header.valid() || header.url().isEmpty())
            continue;
        // From https://www.etsi.org/deliver/etsi_ts/119400_119499/11941105/02.01.01_60/ts_11941105v020101p.pdf section 6.2.2:
        // Examine the HTTP headers included in any main frame navigation response from the server (relating to
        // navigation by the web browser to the address as displayed in the address bar) for a HTTP 'Link' response
        // header (as defined in IETF RFC 8288 [6]) with a rel value of tls-certificate-binding.
        if (!WebCore::LinkRelAttribute(nullptr, header.rel()).isTLSCertificateBinding)
            continue;
        // Section 5.2(3)(a) of the same specification requires the Link header to use a relative
        // reference to the binding, so resolve it against the URL of the response.
        URL url { response.url(), header.url().impl() };
        if (!url.isValid())
            continue;
        if (protocolHostAndPortAreEqual(response.url(), url))
            return QualifiedServerTrustFetch::create(*session, url, m_parameters, *tlsCertificates);
    }
}

void NetworkResourceLoader::initializeReportingEndpoints(const ResourceResponse& response)
{
    auto reportingEndpoints = response.httpHeaderField(HTTPHeaderName::ReportingEndpoints);
    if (!reportingEndpoints.isEmpty())
        m_reportingEndpoints = ReportingScope::parseReportingEndpointsFromHeader(reportingEndpoints, response.url());
}

void NetworkResourceLoader::didRetrieveCacheEntry(std::unique_ptr<NetworkCache::Entry> entry)
{
    LOADER_RELEASE_LOG("didRetrieveCacheEntry:");
    auto response = entry->response();

    // A cached response still carries Use-As-Dictionary, and re-fetching a dictionary is how a page
    // renews its registration, so a cache hit has to register it just as a network response does.
    if (protect(connectionToWebProcess())->compressionDictionaryEnabled()) {
        processUseAsDictionaryHeader(response);
        storeCompressionDictionaryIfNeeded(response, RefPtr { entry->buffer() });
    }

#if ENABLE(CONTENT_FILTERING)
    if (RefPtr contentFilter = m_contentFilter; contentFilter && !contentFilter->responseReceived() && !contentFilter->continueAfterResponseReceived(response))
        return;
#endif

    if (isMainResource())
        didReceiveMainResourceResponse(response);

    initializeReportingEndpoints(response);

    // A cache hit resolved to a real address when the entry was stored, so it needs the same check.
    checkLocalNetworkAccess(originalRequest(), response.url(), response.ipAddressSpace(), [this, protectedThis = Ref { *this }, entry = WTF::move(entry)](std::optional<ResourceError> localNetworkAccessError) mutable {
        if (localNetworkAccessError) {
            LOADER_RELEASE_LOG_ERROR("didRetrieveCacheEntry: Blocked by Local Network Access check");
            didFailLoading(*localNetworkAccessError);
            return;
        }
        continueDidRetrieveCacheEntryAfterLocalNetworkAccessCheck(WTF::move(entry));
    });
}

void NetworkResourceLoader::continueDidRetrieveCacheEntryAfterLocalNetworkAccessCheck(std::unique_ptr<NetworkCache::Entry> entry)
{
    auto response = entry->response();
    recordLocalNetworkAccessFrame(protect(connectionToWebProcess()), response);
    if (!m_firstResponseURL.isValid())
        m_firstResponseURL = response.url();

    if (isMainResource() && shouldInterruptLoadForCSPFrameAncestorsOrXFrameOptions(response)) {
        LOADER_RELEASE_LOG_ERROR("didRetrieveCacheEntry: Stopping load due to CSP Frame-Ancestors or X-Frame-Options");
        response = sanitizeResponseIfPossible(WTF::move(response), ResourceResponse::SanitizationType::CrossOriginSafe);
        send(Messages::WebResourceLoader::StopLoadingAfterXFrameOptionsOrContentSecurityPolicyDenied { response });
        return;
    }
    auto error = m_networkLoadChecker->validateResponse(originalRequest(), response);
    if (!error.isNull()) {
        LOADER_RELEASE_LOG_ERROR("didRetrieveCacheEntry: Failing load due to NetworkLoadChecker::validateResponse");
        didFailLoading(error);
        return;
    }

    if (auto error = doCrossOriginOpenerHandlingOfResponse(response)) {
        LOADER_RELEASE_LOG_ERROR("didRetrieveCacheEntry: Interrupting load due to Cross-Origin-Opener-Policy");
        didFailLoading(*error);
        return;
    }

    addPendingClientSettings(protect(connectionToWebProcess()), response);

    response = sanitizeResponseIfPossible(WTF::move(response), ResourceResponse::SanitizationType::CrossOriginSafe);
    if (isSynchronous()) {
        m_synchronousLoadData->response = WTF::move(response);
        sendReplyToSynchronousRequest(*m_synchronousLoadData, protect(entry->buffer()).get(), { });
        cleanup(LoadResult::Success);
        return;
    }

    bool needsContinueDidReceiveResponseMessage = isMainResource();
    LOADER_RELEASE_LOG("didRetrieveCacheEntry: Sending WebResourceLoader::DidReceiveResponse IPC (needsContinueDidReceiveResponseMessage=%d)", needsContinueDidReceiveResponseMessage);
    removeResolvedCNAMEChainIfNotNeeded(response);
    sendDidReceiveResponseWithPotentialProcessSwap(response, entry->privateRelayed(), needsContinueDidReceiveResponseMessage);

    if (needsContinueDidReceiveResponseMessage) {
        m_response = WTF::move(response);
        m_privateRelayed = entry->privateRelayed();
        m_cacheEntryWaitingForContinueDidReceiveResponse = WTF::move(entry);
    } else {
        sendResultForCacheEntry(WTF::move(entry));
        cleanup(LoadResult::Success);
    }
}

void NetworkResourceLoader::sendResultForCacheEntry(std::unique_ptr<NetworkCache::Entry> entry)
{
    auto dispatchDidFinishResourceLoad = [&] {
#if USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)
        sendDidFinishQuickLookResourceLoadMessage();
#endif // USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)

        NetworkLoadMetrics metrics;
        metrics.markComplete();
        metrics.fromEarlyHints = m_servedFromEarlyHintsPreload;
        if (shouldCaptureExtraNetworkLoadMetrics()) {
            auto additionalMetrics = WebCore::AdditionalNetworkLoadMetricsForWebInspector::create();
            additionalMetrics->requestHeaderBytesSent = 0;
            additionalMetrics->requestBodyBytesSent = 0;
            additionalMetrics->responseHeaderBytesReceived = 0;
            metrics.additionalNetworkLoadMetricsForWebInspector = WTF::move(additionalMetrics);
        }
        metrics.responseBodyBytesReceived = 0;
        metrics.responseBodyDecodedSize = 0;
        send(Messages::WebResourceLoader::DidFinishResourceLoad(WTF::move(metrics)));

        if (shouldSendResourceLoadMessages())
            protect(NetworkProcess::singleton())->parentProcessConnection()->send(Messages::NetworkProcessProxy::ResourceLoadDidCompleteWithError(webPageProxyID(), resourceLoadInfo(), m_response, { }), 0);
    };

    LOADER_RELEASE_LOG("sendResultForCacheEntry:");

#if ENABLE(CONTENT_FILTERING)
    RefPtr contentFilter = m_contentFilter;
#endif

#if ENABLE(SHAREABLE_RESOURCE)
    if (auto handle = entry->shareableResourceHandle()) {
#if ENABLE(CONTENT_FILTERING)
        if (contentFilter && !contentFilter->continueAfterDataReceived(protect(entry->buffer())->makeContiguous())) {
            contentFilter->continueAfterNotifyFinished(m_parameters.request.url());
            contentFilter->stopFilteringMainResource();
            dispatchDidFinishResourceLoad();
            return;
        }
#endif

#if USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)
        if (entry->buffer()) {
            writeTemporaryQuickLookData(*entry->buffer());
            sendDidFinishQuickLookResourceLoadMessage();
        }
#endif // USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)

        send(Messages::WebResourceLoader::DidReceiveResource(WTF::move(*handle)));
        return;
    }
#endif

#if !RELEASE_LOG_DISABLED
    if (shouldLogCookieInformation(protect(m_connection), sessionID()))
        logCookieInformation();
#endif

    RefPtr buffer = entry->buffer();
    sendBuffer(*buffer);
#if ENABLE(CONTENT_FILTERING)
    if (contentFilter) {
        contentFilter->continueAfterNotifyFinished(m_parameters.request.url());
        contentFilter->stopFilteringMainResource();
    }
#endif
    dispatchDidFinishResourceLoad();
}

void NetworkResourceLoader::validateCacheEntry(WebCore::ResourceRequest&& request, std::unique_ptr<NetworkCache::Entry> entry)
{
    LOADER_RELEASE_LOG("validateCacheEntry:");
    ASSERT(!m_networkLoad);

    // After a cached redirect, revalidate the redirect target.
    ResourceRequest revalidationRequest = originalRequest().url() == request.url() ? originalRequest() : WTF::move(request);
    m_requestForCacheEntryValidation = revalidationRequest;

    // If the request is already conditional then the revalidation was not triggered by the disk cache
    // and we should not overwrite the existing conditional headers.
    if (!revalidationRequest.isConditional()) {
        String eTag = entry->response().httpHeaderField(HTTPHeaderName::ETag);
        String lastModified = entry->response().httpHeaderField(HTTPHeaderName::LastModified);
        if (!eTag.isEmpty())
            revalidationRequest.setHTTPHeaderField(HTTPHeaderName::IfNoneMatch, eTag);
        if (!lastModified.isEmpty())
            revalidationRequest.setHTTPHeaderField(HTTPHeaderName::IfModifiedSince, lastModified);
    }

    m_cacheEntryForValidation = WTF::move(entry);

    startNetworkLoad(WTF::move(revalidationRequest), FirstLoad::Yes);
}

void NetworkResourceLoader::dispatchWillSendRequestForCacheEntry(ResourceRequest&& request, std::unique_ptr<NetworkCache::Entry>&& entry)
{
    LOADER_RELEASE_LOG("dispatchWillSendRequestForCacheEntry:");
    ASSERT(entry->redirectRequest());
    ASSERT(!m_isWaitingContinueWillSendRequestForCachedRedirect);

    LOG(NetworkCache, "(NetworkProcess) Executing cached redirect");

    m_isWaitingContinueWillSendRequestForCachedRedirect = true;
    // Like a redirect from the network, this carries the request's conditional headers, not those of the load that stored it.
    ResourceRequest redirectRequest { *entry->redirectRequest() };
    redirectRequest.setConditionalHeadersFrom(request);
    willSendRedirectedRequest(WTF::move(request), WTF::move(redirectRequest), ResourceResponse { entry->response() }, [](auto) { });
}

IPC::Connection* NetworkResourceLoader::messageSenderConnection() const
{
    return &connectionToWebProcess().connection();
}

void NetworkResourceLoader::consumeSandboxExtensionsIfNeeded()
{
    if (!m_didConsumeSandboxExtensions)
        consumeSandboxExtensions();
}

void NetworkResourceLoader::consumeSandboxExtensions()
{
    ASSERT(!m_didConsumeSandboxExtensions);

    if (auto handle = std::exchange(m_parameters.resourceSandboxExtension, { })) {
        if (auto extension = SandboxExtension::create(WTF::move(*handle))) {
            extension->consume();
            m_extensionsToRevoke.append(extension.releaseNonNull());
        }
    }

    for (Ref fileReference : borrow(m_fileReferences))
        fileReference->prepareForFileAccess();

    m_didConsumeSandboxExtensions = true;
}

void NetworkResourceLoader::invalidateSandboxExtensions()
{
    if (m_didConsumeSandboxExtensions) {
        for (auto extension : std::exchange(m_extensionsToRevoke, { }))
            extension->revoke();

        for (Ref fileReference : borrow(m_fileReferences))
            fileReference->revokeFileAccess();

        m_didConsumeSandboxExtensions = false;
    }

    m_fileReferences.clear();
}

bool NetworkResourceLoader::shouldCaptureExtraNetworkLoadMetrics() const
{
    return m_shouldCaptureExtraNetworkLoadMetrics;
}

bool NetworkResourceLoader::crossOriginAccessControlCheckEnabled() const
{
    return m_parameters.crossOriginAccessControlCheckEnabled;
}

#if !RELEASE_LOG_DISABLED
bool NetworkResourceLoader::shouldLogCookieInformation(NetworkConnectionToWebProcess& connection, PAL::SessionID sessionID)
{
    if (CheckedPtr session = NetworkProcess::singleton().networkSession(sessionID))
        return session->shouldLogCookieInformation();
    return false;
}

static String escapeForJSON(const String& s)
{
    return makeStringByReplacingAll(makeStringByReplacingAll(s, '\\', "\\\\"_s), '"', "\\\""_s);
}

template<typename IdentifierType, typename ThreadSafety>
static String escapeIDForJSON(const std::optional<ObjectIdentifierGeneric<IdentifierType, ThreadSafety>>& value)
{
    return value ? String::number(value->toUInt64()) : "None"_str;
}

void NetworkResourceLoader::logCookieInformation() const
{
    ASSERT(shouldLogCookieInformation(protect(m_connection), sessionID()));

    CheckedPtr networkStorageSession = protect(NetworkProcess::singleton())->storageSession(sessionID());
    ASSERT(networkStorageSession);

    logCookieInformation(protect(m_connection), "NetworkResourceLoader"_s, reinterpret_cast<const void*>(this), *networkStorageSession, originalRequest().firstPartyForCookies(), SameSiteInfo::create(originalRequest()), originalRequest().url(), originalRequest().httpReferrer(), frameID(), webPageProxyID(), coreIdentifier());
}

static void logBlockedCookieInformation(NetworkConnectionToWebProcess& connection, ASCIILiteral label, const void* loggedObject, const NetworkStorageSession& networkStorageSession, const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, const String& referrer, std::optional<FrameIdentifier> frameID, std::optional<WebPageProxyIdentifier> webPageProxyID, std::optional<WebCore::ResourceLoaderIdentifier> identifier)
{
    ASSERT(NetworkResourceLoader::shouldLogCookieInformation(connection, networkStorageSession.sessionID()));

    auto escapedURL = escapeForJSON(url.string());
    auto escapedFirstParty = escapeForJSON(firstParty.string());
    auto escapedFrameID = escapeIDForJSON(frameID);
    auto escapedWebPageProxyID = escapeIDForJSON(webPageProxyID);
    auto escapedIdentifier = escapeIDForJSON(identifier);
    auto escapedReferrer = escapeForJSON(referrer);

#define LOCAL_LOG_IF_ALLOWED(fmt, ...) RELEASE_LOG_IF(connection.isAlwaysOnLoggingAllowed(), Network, "%p - %s::" fmt, loggedObject, label, ##__VA_ARGS__)
#define LOCAL_LOG(str, ...) \
    LOCAL_LOG_IF_ALLOWED("logCookieInformation: BLOCKED cookie access for webPageProxyID=%s, frameID=%s, resourceID=%s, firstParty=%s: " str, makeUTF8CString(escapedWebPageProxyID), makeUTF8CString(escapedFrameID), makeUTF8CString(escapedIdentifier), makeUTF8CString(escapedFirstParty), ##__VA_ARGS__)

    LOCAL_LOG("{ \"url\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedURL));
    LOCAL_LOG("  \"partition\": \"%" PUBLIC_LOG_STRING "\",", "BLOCKED");
    LOCAL_LOG("  \"hasStorageAccess\": %" PUBLIC_LOG_STRING ",", "false");
    LOCAL_LOG("  \"referer\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedReferrer));
    LOCAL_LOG("  \"isSameSite\": \"%" PUBLIC_LOG_STRING "\",", sameSiteInfo.isSameSite ? "true" : "false");
    LOCAL_LOG("  \"isTopSite\": \"%" PUBLIC_LOG_STRING "\",", sameSiteInfo.isTopSite ? "true" : "false");
    LOCAL_LOG("  \"cookies\": []");
    LOCAL_LOG("  }");
#undef LOCAL_LOG
#undef LOCAL_LOG_IF_ALLOWED
}

static void logCookieInformationInternal(NetworkConnectionToWebProcess& connection, ASCIILiteral label, const void* loggedObject, const NetworkStorageSession& networkStorageSession, const URL& firstParty, const WebCore::SameSiteInfo& sameSiteInfo, const URL& url, const String& referrer, std::optional<FrameIdentifier> frameID, std::optional<WebPageProxyIdentifier> webPageProxyID, std::optional<WebCore::ResourceLoaderIdentifier> identifier)
{
    ASSERT(NetworkResourceLoader::shouldLogCookieInformation(connection, networkStorageSession.sessionID()));

    Vector<WebCore::Cookie> cookies;
    if (!networkStorageSession.getRawCookies(firstParty, sameSiteInfo, url, frameID, webPageProxyID, ApplyTrackingPrevention::Yes, ShouldRelaxThirdPartyCookieBlocking::No, cookies))
        return;

    auto escapedURL = escapeForJSON(url.string());
    auto escapedPartition = escapeForJSON(emptyString());
    auto escapedReferrer = escapeForJSON(referrer);
    auto escapedFrameID = escapeIDForJSON(frameID);
    auto escapedWebPageProxyID = escapeIDForJSON(webPageProxyID);
    auto escapedIdentifier = escapeIDForJSON(identifier);
    bool hasStorageAccess = (frameID && webPageProxyID) ? networkStorageSession.hasStorageAccess(WebCore::RegistrableDomain { url }, WebCore::RegistrableDomain { firstParty }, frameID, webPageProxyID) : false;

#define LOCAL_LOG_IF_ALLOWED(fmt, ...) RELEASE_LOG_IF(connection.isAlwaysOnLoggingAllowed(), Network, "%p - %s::" fmt, loggedObject, label, ##__VA_ARGS__)
#define LOCAL_LOG(str, ...) \
    LOCAL_LOG_IF_ALLOWED("logCookieInformation: webPageProxyID=%s, frameID=%s, resourceID=%s: " str, makeUTF8CString(escapedWebPageProxyID), makeUTF8CString(escapedFrameID), makeUTF8CString(escapedIdentifier), ##__VA_ARGS__)

    LOCAL_LOG("{ \"url\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedURL));
    LOCAL_LOG("  \"partition\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedPartition));
    LOCAL_LOG("  \"hasStorageAccess\": %" PUBLIC_LOG_STRING ",", hasStorageAccess ? "true" : "false");
    LOCAL_LOG("  \"referer\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedReferrer));
    LOCAL_LOG("  \"isSameSite\": \"%" PUBLIC_LOG_STRING "\",", sameSiteInfo.isSameSite ? "true" : "false");
    LOCAL_LOG("  \"isTopSite\": \"%" PUBLIC_LOG_STRING "\",", sameSiteInfo.isTopSite ? "true" : "false");
    LOCAL_LOG("  \"cookies\": [");

    auto size = cookies.size();
    decltype(size) count = 0;
    for (const auto& cookie : borrow(cookies)) {
        auto trailingComma = ","_s;
        if (++count == size)
            trailingComma = ""_s;

        auto escapedName = escapeForJSON(cookie.name);
        auto escapedValue = escapeForJSON(cookie.value);
        auto escapedDomain = escapeForJSON(cookie.domain);
        auto escapedPath = escapeForJSON(cookie.path);
        auto escapedComment = escapeForJSON(cookie.comment);
        auto escapedCommentURL = escapeForJSON(cookie.commentURL.string());
        // FIXME: Log Same-Site policy for each cookie. See <https://bugs.webkit.org/show_bug.cgi?id=184894>.

        LOCAL_LOG("  { \"name\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedName));
        LOCAL_LOG("    \"value\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedValue));
        LOCAL_LOG("    \"domain\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedDomain));
        LOCAL_LOG("    \"path\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedPath));
        LOCAL_LOG("    \"created\": %f,", cookie.created);
        LOCAL_LOG("    \"expires\": %f,", cookie.expires.value_or(0));
        LOCAL_LOG("    \"httpOnly\": %" PUBLIC_LOG_STRING ",", cookie.httpOnly ? "true" : "false");
        LOCAL_LOG("    \"secure\": %" PUBLIC_LOG_STRING ",", cookie.secure ? "true" : "false");
        LOCAL_LOG("    \"session\": %" PUBLIC_LOG_STRING ",", cookie.session ? "true" : "false");
        LOCAL_LOG("    \"comment\": \"%" PUBLIC_LOG_STRING "\",", makeUTF8CString(escapedComment));
        LOCAL_LOG("    \"commentURL\": \"%" PUBLIC_LOG_STRING "\"", makeUTF8CString(escapedCommentURL));
        LOCAL_LOG("  }%" PUBLIC_LOG_STRING, trailingComma.characters());
    }
    LOCAL_LOG("]}");
#undef LOCAL_LOG
#undef LOCAL_LOG_IF_ALLOWED
}

void NetworkResourceLoader::logCookieInformation(NetworkConnectionToWebProcess& connection, ASCIILiteral label, const void* loggedObject, const NetworkStorageSession& networkStorageSession, const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, const String& referrer, std::optional<FrameIdentifier> frameID, std::optional<WebPageProxyIdentifier> webPageProxyID, std::optional<WebCore::ResourceLoaderIdentifier> identifier)
{
    ASSERT(shouldLogCookieInformation(connection, networkStorageSession.sessionID()));

    if (networkStorageSession.shouldBlockCookies(firstParty, url, frameID, webPageProxyID, ShouldRelaxThirdPartyCookieBlocking::No, IsKnownCrossSiteTracker::No))
        logBlockedCookieInformation(connection, label, loggedObject, networkStorageSession, firstParty, sameSiteInfo, url, referrer, frameID, webPageProxyID, identifier);
    else
        logCookieInformationInternal(connection, label, loggedObject, networkStorageSession, firstParty, sameSiteInfo, url, referrer, frameID, webPageProxyID, identifier);
}
#endif // !RELEASE_LOG_DISABLED

void NetworkResourceLoader::addConsoleMessage(MessageSource messageSource, MessageLevel messageLevel, const String& message, unsigned long)
{
    send(Messages::WebPage::AddConsoleMessage { frameID(),  messageSource, messageLevel, message, coreIdentifier() }, pageID());
}

void NetworkResourceLoader::enqueueSecurityPolicyViolationEvent(WebCore::SecurityPolicyViolationEventInit&& eventInit)
{
    send(Messages::WebPage::EnqueueSecurityPolicyViolationEvent { frameID(), WTF::move(eventInit) }, pageID());
}

void NetworkResourceLoader::logSlowCacheRetrieveIfNeeded(const NetworkCache::Cache::RetrieveInfo& info)
{
#if RELEASE_LOG_DISABLED
    UNUSED_PARAM(info);
#else
    auto duration = info.completionTime - info.startTime;
    if (duration < 1_s)
        return;
    LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Took %.0fms, priority %d", duration.milliseconds(), info.priority);
    if (info.speculativeLoadDecision && *info.speculativeLoadDecision == NetworkCache::SpeculativeLoadDecision::Yes)
        LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Was speculative load");
    if (!info.storageTimings.startTime)
        return;
    LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Storage retrieve time %.0fms", (info.storageTimings.completionTime - info.storageTimings.startTime).milliseconds());
    if (info.storageTimings.dispatchTime) {
        auto time = (info.storageTimings.dispatchTime - info.storageTimings.startTime).milliseconds();
        auto count = info.storageTimings.dispatchCountAtDispatch - info.storageTimings.dispatchCountAtStart;
        LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Dispatch delay %.0fms, dispatched %zu resources first", time, count);
    }
    if (info.storageTimings.recordIOStartTime)
        LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Record I/O time %.0fms", (info.storageTimings.recordIOEndTime - info.storageTimings.recordIOStartTime).milliseconds());
    if (info.storageTimings.blobIOStartTime)
        LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Blob I/O time %.0fms", (info.storageTimings.blobIOEndTime - info.storageTimings.blobIOStartTime).milliseconds());
    if (info.storageTimings.synchronizationInProgressAtDispatch)
        LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Synchronization was in progress");
    if (info.storageTimings.shrinkInProgressAtDispatch)
        LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Shrink was in progress");
    if (info.storageTimings.wasCanceled)
        LOADER_RELEASE_LOG("logSlowCacheRetrieveIfNeeded: Retrieve was canceled");
#endif
}

bool NetworkResourceLoader::isCrossOriginPrefetch() const
{
    return parameters().isInitiatorPrefetch && !protect(m_parameters.sourceOrigin)->canRequest(originalRequest().url(), connectionToWebProcess().originAccessPatterns());
}

void NetworkResourceLoader::setWorkerStart(MonotonicTime value)
{
    if (!m_serviceWorkerTimingInfo)
        m_serviceWorkerTimingInfo = ServiceWorkerTimingInfo { };
    m_serviceWorkerTimingInfo->workerStart = value;
}

void NetworkResourceLoader::setWorkerRouterEvaluationStart(MonotonicTime time)
{
    if (!m_serviceWorkerTimingInfo)
        m_serviceWorkerTimingInfo = ServiceWorkerTimingInfo { };
    m_serviceWorkerTimingInfo->workerRouterEvaluationStart = time;
}

void NetworkResourceLoader::setWorkerCacheLookupStart(MonotonicTime time)
{
    if (!m_serviceWorkerTimingInfo)
        m_serviceWorkerTimingInfo = ServiceWorkerTimingInfo { };
    m_serviceWorkerTimingInfo->workerCacheLookupStart = time;
}

void NetworkResourceLoader::setWorkerMatchedRouterSource(WebCore::RouterSourceEnum source)
{
    if (!m_serviceWorkerTimingInfo)
        m_serviceWorkerTimingInfo = ServiceWorkerTimingInfo { };
    m_serviceWorkerTimingInfo->workerMatchedRouterSource = source;
}

void NetworkResourceLoader::setWorkerFinalRouterSource(WebCore::RouterSourceEnum source)
{
    if (!m_serviceWorkerTimingInfo || !m_serviceWorkerTimingInfo->workerMatchedRouterSource)
        return;

    m_serviceWorkerTimingInfo->workerFinalRouterSource = source;
}

void NetworkResourceLoader::startWithServiceWorker()
{
    LOADER_RELEASE_LOG("startWithServiceWorker:");

    CompletionHandler<void(ResourceRequest)> completionHandler = [protectedThis = Ref { *this }](ResourceRequest&& request) {
        ASSERT(RunLoop::isMain());

        if (request.isNull())
            return;

        if (protectedThis->m_isDone) {
            LOADER_RELEASE_LOG_WITH_THIS(protectedThis, "startWithServiceWorker: Load was cleaned up while waiting, not starting");
            return;
        }

        ASSERT(!protectedThis->m_serviceWorkerFetchTask);
        protectedThis->m_serviceWorkerFetchTask = protect(protectedThis->connectionToWebProcess())->createFetchTask(protectedThis, request);
        if (protectedThis->m_serviceWorkerFetchTask) {
            LOADER_RELEASE_LOG_WITH_THIS(protectedThis, "startWithServiceWorker: Created a ServiceWorkerFetchTask (fetchIdentifier=%" PRIu64 ")", protectedThis->m_serviceWorkerFetchTask->fetchIdentifier().toUInt64());
            return;
        }

        if (protectedThis->abortIfServiceWorkersOnly())
            return;

        protectedThis->startRequest(WTF::move(request));
    };

    ResourceRequest newRequest { originalRequest() };
#if ENABLE(CONTENT_FILTERING)
    startContentFiltering(WTF::move(newRequest), WTF::move(completionHandler));
#else
    completionHandler(WTF::move(newRequest));
#endif
}

bool NetworkResourceLoader::abortIfServiceWorkersOnly()
{
    if (m_parameters.serviceWorkersMode != ServiceWorkersMode::Only)
        return false;

    LOADER_RELEASE_LOG_ERROR("abortIfServiceWorkersOnly: Aborting load because the service worker did not handle the load and serviceWorkerMode only allows service workers");
    send(Messages::WebResourceLoader::ServiceWorkerDidNotHandle { }, coreIdentifier());
    abort();
    return true;
}

void NetworkResourceLoader::serviceWorkerDidNotHandle(ServiceWorkerFetchTask* fetchTask)
{
    LOADER_RELEASE_LOG("serviceWorkerDidNotHandle: (fetchIdentifier=%" PRIu64 ")", fetchTask ? fetchTask->fetchIdentifier().toUInt64() : 0);
    RELEASE_ASSERT(m_serviceWorkerFetchTask.get() == fetchTask);

    if (abortIfServiceWorkersOnly())
        return;

    if (RefPtr serviceWorkerFetchTask = m_serviceWorkerFetchTask) {
        auto newRequest = serviceWorkerFetchTask->takeRequest();
        m_serviceWorkerFetchTask = nullptr;

        if (RefPtr networkLoad = m_networkLoad)
            networkLoad->updateRequestAfterRedirection(newRequest);

        LOADER_RELEASE_LOG("serviceWorkerDidNotHandle: Restarting network load for redirect");
        restartNetworkLoad(WTF::move(newRequest), [] (auto) { });
        return;
    }
    start();
}

bool NetworkResourceLoader::isAppInitiated()
{
    return m_parameters.request.isAppInitiated();
}

WebCore::FrameIdentifier NetworkResourceLoader::frameIdentifierForReport() const
{
    // Reports are sent to the parent frame when they are for a main resource.
    if (isMainResource() && m_parameters.parentFrameID)
        return *m_parameters.parentFrameID;
    return frameID();
}

const URL& NetworkResourceLoader::contextURLForReport() const
{
    if (m_parameters.workerURL.isValid())
        return m_parameters.workerURL;
    auto& url = isMainResource() ? m_parameters.parentFrameURL : m_parameters.frameURL;
    return url.isValid() ? url : aboutBlankURL();
}

void NetworkResourceLoader::notifyReportObservers(Ref<Report>&& report)
{
    if (auto& clientIdentifier = m_parameters.options.clientIdentifier; clientIdentifier && m_parameters.workerURL.isValid()) {
        protect(connectionToWebProcess().connection())->send(Messages::NetworkProcessConnection::NotifyWorkerReportObservers { ScriptExecutionContextIdentifier { *clientIdentifier, connectionToWebProcess().webProcessIdentifier() }, report }, 0);
        return;
    }
    send(Messages::WebPage::NotifyReportObservers { frameIdentifierForReport(), report }, pageID());
}

String NetworkResourceLoader::endpointURIForToken(const String& reportTo) const
{
    return m_reportingEndpoints.get(reportTo);
}

void NetworkResourceLoader::sendReportToEndpoints(const URL& baseURL, std::span<const String> endpointURIs, std::span<const String> endpointTokens, Ref<FormData>&& report, WebCore::ViolationReportType reportType)
{
    Vector<String> updatedEndpointURIs = endpointURIs;
    Vector<String> updatedEndpointTokens;
    for (auto& token : endpointTokens) {
        if (auto url = endpointURIForToken(token); !url.isEmpty())
            updatedEndpointURIs.append(WTF::move(url));
        else
            updatedEndpointTokens.append(token);
    }

    // FIXME: A worker's reports should go to the worker's endpoints, but workers don't parse Reporting-Endpoints, so this uses its owner document's.
    auto [targetPageID, targetFrameID, targetConnection] = [&]() -> std::tuple<WebCore::PageIdentifier, WebCore::FrameIdentifier, Ref<NetworkConnectionToWebProcess>> {
        if (auto& requester = m_parameters.navigationRequester; requester && requester->pageID && requester->frameID && requester->processIdentifier) {
            if (RefPtr requesterConnection = protect(NetworkProcess::singleton())->webProcessConnection(*requester->processIdentifier))
                return { *requester->pageID, *requester->frameID, requesterConnection.releaseNonNull() };
        }
        return { pageID(), frameIdentifierForReport(), connectionToWebProcess() };
    }();

    targetConnection->connection().send(Messages::WebPage::SendReportToEndpoints { targetFrameID, baseURL, updatedEndpointURIs, updatedEndpointTokens, IPC::FormDataReference { WTF::move(report) }, reportType }, targetPageID.toUInt64());
}

#if ENABLE(CONTENT_FILTERING)
bool NetworkResourceLoader::continueAfterServiceWorkerReceivedData(const WebCore::SharedBuffer& buffer)
{
    RefPtr contentFilter = m_contentFilter;
    if (!contentFilter)
        return true;
    return contentFilter->continueAfterDataReceived(buffer);
}

bool NetworkResourceLoader::continueAfterServiceWorkerReceivedResponse(const ResourceResponse& response)
{
    RefPtr contentFilter = m_contentFilter;
    if (!contentFilter)
        return true;
    return contentFilter->continueAfterResponseReceived(response);
}

void NetworkResourceLoader::serviceWorkerDidFinish()
{
    RefPtr contentFilter = m_contentFilter;
    if (!contentFilter)
        return;
    contentFilter->continueAfterNotifyFinished(m_parameters.request.url());
    contentFilter->stopFilteringMainResource();
}

void NetworkResourceLoader::dataReceivedThroughContentFilter(const SharedBuffer& buffer)
{
    sendDidReceiveDataMessage(buffer);
}

WebCore::ResourceError NetworkResourceLoader::contentFilterDidBlock(WebCore::ContentFilterUnblockHandler&& unblockHandler, String&& unblockRequestDeniedScript)
{
    auto error = WebKit::blockedByContentFilterError(m_parameters.request);

    m_unblockHandler = WTF::move(unblockHandler);
    m_unblockRequestDeniedScript = unblockRequestDeniedScript;

    RefPtr contentFilter = m_contentFilter;
    if (m_unblockHandler.needsUIProcess()) {
        if (contentFilter) {
            contentFilter->setBlockedError(error);
            contentFilter->handleProvisionalLoadFailure(error);
        }
    } else {
        m_unblockHandler.requestUnblockAsync([this, protectedThis = Ref { *this }, contentFilter = WTF::move(contentFilter)](bool unblocked) mutable {
            m_unblockHandler.setUnblockedAfterRequest(unblocked);

            ResourceRequest request;
            if (m_wasStarted || unblocked)
                request = m_parameters.request;
            else
                request = ResourceRequest(URL { aboutBlankURL() });
            auto error = WebKit::blockedByContentFilterError(request);
            if (contentFilter) {
                contentFilter->setBlockedError(error);
                contentFilter->handleProvisionalLoadFailure(error);
            }
        });
    }
    return error;
}

void NetworkResourceLoader::cancelMainResourceLoadForContentFilter(const WebCore::ResourceError& error)
{
    RELEASE_ASSERT(m_contentFilter);
}

void NetworkResourceLoader::handleProvisionalLoadFailureFromContentFilter(const URL& blockedPageURL, WebCore::SubstituteData&& substituteData)
{
    protect(NetworkProcess::singleton())->addAllowedFirstPartyDomainForCookies(m_connection->webProcessIdentifier(), RegistrableDomain { WebCore::ContentFilter::blockedPageURL() }, LoadedWebArchive::No, [] { });
    send(Messages::WebResourceLoader::ContentFilterDidBlockLoad(m_unblockHandler, m_unblockRequestDeniedScript, m_contentFilter->blockedError(), blockedPageURL, substituteData));
}

#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
String NetworkResourceLoader::webContentRestrictionsConfigurationPath() const
{
    if (CheckedPtr session = NetworkProcess::singleton().networkSession(sessionID()))
        return session->webContentRestrictionsConfigurationFile();

    return emptyString();
}
#endif
#endif // ENABLE(CONTENT_FILTERING)

void NetworkResourceLoader::useRedirectionForCurrentNavigation(WebCore::ResourceResponse&& response)
{
    LOADER_RELEASE_LOG("useRedirectionForCurrentNavigation");

    ASSERT(isMainFrameLoad());
    ASSERT(response.isRedirection());

    m_redirectionForCurrentNavigation = makeUnique<WebCore::ResourceResponse>(WTF::move(response));
}

void NetworkResourceLoader::sendDidReceiveDataMessage(const FragmentedSharedBuffer& buffer)
{
    RefPtr networkLoad = m_networkLoad;
    auto bytesTransferredOverNetwork = networkLoad ? networkLoad->bytesTransferredOverNetwork() : 0;

#if ENABLE(CONTENT_EXTENSIONS)
    updateBytesTransferredOverNetwork(bytesTransferredOverNetwork);
#endif

#if USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)
    writeTemporaryQuickLookData(buffer);
#endif

    // Transfer memory footprint of the buffer to the receiving WebProcess. We have to use the
    // default ledger rather than the network ledger here since the latter requires an entitlement.
    auto data = IPC::SharedBufferReference { buffer };
    data.transferOwnershipToReceiver(WebCore::MemoryLedger::Default);
    send(Messages::WebResourceLoader::DidReceiveData(WTF::move(data), bytesTransferredOverNetwork));
}

#if ENABLE(CONTENT_EXTENSIONS)
void NetworkResourceLoader::updateBytesTransferredOverNetwork(size_t bytesTransferredOverNetwork)
{
    CheckedSize delta = bytesTransferredOverNetwork - m_bytesTransferredOverNetwork;
    ASSERT(!delta.hasOverflowed());
    m_bytesTransferredOverNetwork = bytesTransferredOverNetwork;

    if (!delta)
        return;

    WTF::switchOn(m_parameters.workerIdentifier,
        [&] (std::monostate) { },
        [protectedThis = Ref { *this }, delta] (WebCore::SharedWorkerIdentifier& workerIdentifier) {
            protectedThis->reportNetworkUsageToAllSharedWorkerObjects(workerIdentifier, delta);
        },
        [protectedThis = Ref { *this }, delta] (WebCore::ServiceWorkerIdentifier& workerIdentifier) {
            protectedThis->reportNetworkUsageToAllServiceWorkerClients(workerIdentifier, delta);
        }
    );
}

void NetworkResourceLoader::reportNetworkUsageToAllSharedWorkerObjects(WebCore::SharedWorkerIdentifier identifier, size_t delta)
{
    ASSERT(delta);

    if (CheckedPtr session = NetworkProcess::singleton().networkSession(sessionID())) {
        if (CheckedPtr server = session->sharedWorkerServer())
            server->reportNetworkUsageToAllSharedWorkerObjects(identifier, delta);
    }
}

void NetworkResourceLoader::reportNetworkUsageToAllServiceWorkerClients(WebCore::ServiceWorkerIdentifier identifier, size_t delta)
{
    ASSERT(delta);

    if (CheckedPtr session = NetworkProcess::singleton().networkSession(sessionID())) {
        if (RefPtr server = session->swServer())
            server->reportNetworkUsageToAllWorkerClients(identifier, delta);
    }
}
#endif

#if USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)
void NetworkResourceLoader::removeQuickLookTemporaryFilesIfNeeded(const String& path)
{
    uint64_t totalSize = 0;
    FileSystem::traverseDirectory(path.impl(), [&](const String& fileName, FileSystem::FileType fileType) {
        if (fileType == FileSystem::FileType::Directory && fileName.startsWith("QuickLook"_s)) {
            auto size = FileSystem::directorySize(FileSystem::pathByAppendingComponent(path, fileName));
            if (size)
                totalSize += *size;
        }
    });

    constexpr uint64_t maxDirectorySize = 1024 * 1024 * 1024;

    if (totalSize < maxDirectorySize)
        return;

    FileSystem::traverseDirectory(path.impl(), [&](const String& fileName, FileSystem::FileType fileType) {
        if (fileType == FileSystem::FileType::Directory && fileName.startsWith("QuickLook"_s)) {
            String tempQuickLookDirectory = FileSystem::pathByAppendingComponent(path, fileName);
            FileSystem::traverseDirectory(tempQuickLookDirectory.impl(), [&](const String& fileName, FileSystem::FileType fileType) {
                FileSystem::deleteFile(FileSystem::pathByAppendingComponent(tempQuickLookDirectory, fileName));
            });
            FileSystem::deleteEmptyDirectory(tempQuickLookDirectory.impl());
        }
    });
}

void NetworkResourceLoader::sendDidFinishQuickLookResourceLoadMessage()
{
    if (isMainResource() && PreviewConverter::supportsMIMEType(m_response.mimeType())) {
        URL temporaryQuickLookFileURL = URL::fileURLWithFileSystemPath(m_temporaryQuickLookFilename);
        m_temporaryQuickLookFileHandle = { };
        auto handle = SandboxExtension::createHandle(m_temporaryQuickLookFilename, SandboxExtension::Type::ReadOnly);
        if (handle)
            send(Messages::WebResourceLoader::DidFinishQuickLookResourceLoad(temporaryQuickLookFileURL, WTF::move(*handle)));
    }
}

void NetworkResourceLoader::writeTemporaryQuickLookData(const WebCore::FragmentedSharedBuffer& buffer)
{
    if (isMainResource() && PreviewConverter::supportsMIMEType(m_response.mimeType())) {
        if (m_temporaryQuickLookFilename.isEmpty()) {
            String uniqueTemporaryDirectory = FileSystem::createTemporaryDirectory("QuickLook"_si);
            removeQuickLookTemporaryFilesIfNeeded(FileSystem::parentPath(uniqueTemporaryDirectory.impl()));
            m_temporaryQuickLookFilename = FileSystem::pathByAppendingComponent(uniqueTemporaryDirectory, m_response.url().lastPathComponent().toString());
            m_temporaryQuickLookFileHandle = FileSystem::openFile(m_temporaryQuickLookFilename.impl(), FileSystem::FileOpenMode::ReadWrite, FileSystem::FileAccessPermission::User);
        }
        constexpr uint64_t maxFileSize = 1024 * 1024 * 1024;
        auto currentSize = FileSystem::fileSize(m_temporaryQuickLookFilename.impl());
        if (currentSize && *currentSize > maxFileSize) {
            m_temporaryQuickLookFileHandle = { };
            FileSystem::deleteFile(m_temporaryQuickLookFilename.impl());
        } else
            buffer.forEachSegment([&](auto span) { m_temporaryQuickLookFileHandle.write(span); });
    }
}
#endif // USE(QUICK_LOOK) && ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)

} // namespace WebKit

#undef LOADER_RELEASE_LOG
#undef LOADER_RELEASE_LOG_ERROR
