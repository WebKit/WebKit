/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "SubresourceLoader.h"

#include "CachedRawResource.h"
#include "CachedScript.h"
#include "CrossOriginAccessControl.h"
#include "DiagnosticLoggingClient.h"
#include "DiagnosticLoggingKeys.h"
#include "DiagnosticLoggingResultType.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentPrefetcher.h"
#include "DocumentResourceLoader.h"
#include "Frame.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "FrameLoader.h"
#include "HTMLFrameOwnerElement.h"
#include "HTTPParsers.h"
#include "HTTPStatusCodes.h"
#include "InspectorNetworkAgent.h"
#include "LoaderStrategy.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "Logging.h"
#include "MemoryCache.h"
#include "OriginAccessPatterns.h"
#include "PlatformStrategies.h"
#include "RemoteFrame.h"
#include "ResourceLoadObserver.h"
#include "ResourceTiming.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "SubresourceIntegrity.h"
#include <wtf/CompletionHandler.h>
#include <wtf/Ref.h>
#include <wtf/StdLibExtras.h>
#include <wtf/SystemTracing.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>
#include "LocalFrameInlines.h"

#if PLATFORM(IOS_FAMILY)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if ENABLE(CONTENT_EXTENSIONS)
#include "ResourceLoadInfo.h"
#endif

#if USE(QUICK_LOOK)
#include "LegacyPreviewLoader.h"
#include "PreviewConverter.h"
#endif

#undef SUBRESOURCELOADER_RELEASE_LOG
#undef SUBRESOURCELOADER_RELEASE_LOG_ERROR
#define PAGE_ID (this->frame() && this->frame()->pageID() ? this->frame()->pageID()->toUInt64() : 0)
#define FRAME_ID (this->frame() ? this->frame()->frameID().toUInt64() : 0)
#if RELEASE_LOG_DISABLED
#define SUBRESOURCELOADER_RELEASE_LOG(fmt, ...) UNUSED_VARIABLE(this)
#define SUBRESOURCELOADER_RELEASE_LOG_ERROR(fmt, ...) UNUSED_VARIABLE(this)
#else
#define SUBRESOURCELOADER_RELEASE_LOG(fmt, ...) RELEASE_LOG_FORWARDABLE(ResourceLoading, fmt, PAGE_ID, FRAME_ID, identifier() ? identifier()->toUInt64() : 0, ##__VA_ARGS__)
#define SUBRESOURCELOADER_RELEASE_LOG_ERROR(fmt, ...) RELEASE_LOG_ERROR(ResourceLoading, "%p - [pageID=%" PRIu64 ", frameID=%" PRIu64 ", frameLoader=%p, resourceID=%" PRIu64 "] SubresourceLoader::" fmt, this, PAGE_ID, FRAME_ID, frameLoader(), identifier() ? identifier()->toUInt64() : 0, ##__VA_ARGS__)
#endif

namespace WebCore {

SubresourceLoader::RequestCountTracker::RequestCountTracker(CachedResourceLoader& cachedResourceLoader, const CachedResource& resource)
    : m_cachedResourceLoader(&cachedResourceLoader)
    , m_resource(resource)
{
    cachedResourceLoader.incrementRequestCount(resource);
}

SubresourceLoader::RequestCountTracker::RequestCountTracker(RequestCountTracker&& other)
    : m_cachedResourceLoader(std::exchange(other.m_cachedResourceLoader, nullptr))
    , m_resource(std::exchange(other.m_resource, nullptr))
{
}

auto SubresourceLoader::RequestCountTracker::operator=(RequestCountTracker&& other) -> RequestCountTracker&
{
    m_cachedResourceLoader = std::exchange(other.m_cachedResourceLoader, nullptr);
    m_resource = std::exchange(other.m_resource, nullptr);
    return *this;
}

SubresourceLoader::RequestCountTracker::~RequestCountTracker()
{
    RefPtr cachedResourceLoader = m_cachedResourceLoader;
    RefPtr resource = m_resource;
    if (cachedResourceLoader && resource)
        cachedResourceLoader->decrementRequestCount(*resource);
}

SubresourceLoader::SubresourceLoader(LocalFrame& frame, CachedResource& resource, const ResourceLoaderOptions& options)
    : ResourceLoader(frame, options)
    , m_resource(resource)
    , m_state(Uninitialized)
    , m_requestCountTracker(std::in_place, protect(frame.document())->cachedResourceLoader(), resource)
{
#if ENABLE(CONTENT_EXTENSIONS)
    m_resourceType = ContentExtensions::toResourceType(resource.type(), resource.resourceRequest().requester(), frame.isMainFrame());
#endif

    m_site = CachedResourceLoader::computeFetchMetadataSite(resource.resourceRequest(), resource.type(), options.mode, frame, frame.isMainFrame() && m_documentLoader && m_documentLoader->isRequestFromClientOrUserInput(), protect(m_documentLoader).get());
    ASSERT(!resource.resourceRequest().hasHTTPHeaderField(HTTPHeaderName::SecFetchSite) || resource.resourceRequest().httpHeaderField(HTTPHeaderName::SecFetchSite) == convertEnumerationToString(m_site) || m_site == FetchMetadataSite::None);
}

SubresourceLoader::~SubresourceLoader()
{
    ASSERT(m_state != Initialized);
    ASSERT(reachedTerminalState());
}

void SubresourceLoader::create(LocalFrame& frame, CachedResource& resource, ResourceRequest&& request, const ResourceLoaderOptions& options, CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&& completionHandler)
{
    Ref subloader = adoptRef(*new SubresourceLoader(frame, resource, options));
#if PLATFORM(IOS_FAMILY)
    if (!WTF::IOSApplication::isWebProcess()) {
        // On iOS, do not invoke synchronous resource load delegates while resource load scheduling
        // is disabled to avoid re-entering style selection from a different thread (see <rdar://problem/9121719>).
        // FIXME: This should be fixed for all ports in <https://bugs.webkit.org/show_bug.cgi?id=56647>.
        subloader->m_iOSOriginalRequest = request;
        return completionHandler(WTF::move(subloader));
    }
#endif
    subloader->init(WTF::move(request), [subloader, completionHandler = WTF::move(completionHandler)] (bool initialized) mutable {
        if (!initialized)
            return completionHandler(nullptr);
        completionHandler(WTF::move(subloader));
    });
}
    
#if PLATFORM(IOS_FAMILY)
void SubresourceLoader::startLoading()
{
    // FIXME: this should probably be removed.
    ASSERT(!WTF::IOSApplication::isWebProcess());
    init(ResourceRequest(m_iOSOriginalRequest), [this, protectedThis = Ref { *this }] (bool success) {
        if (!success)
            return;
        m_iOSOriginalRequest = ResourceRequest();
        start();
    });
}
#endif

void SubresourceLoader::cancelIfNotFinishing()
{
    if (m_state != Initialized)
        return;

    ResourceLoader::cancel();
}

void SubresourceLoader::init(ResourceRequest&& request, CompletionHandler<void(bool)>&& completionHandler)
{
    ResourceLoader::init(WTF::move(request), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] (bool initialized) mutable {
        if (!initialized)
            return completionHandler(false);
        RefPtr documentLoader = this->documentLoader();
        if (!documentLoader) {
            ASSERT_NOT_REACHED();
            SUBRESOURCELOADER_RELEASE_LOG_ERROR("init: resource load canceled because document loader is null");
            return completionHandler(false);
        }
        ASSERT(!reachedTerminalState());
        m_state = Initialized;
        documentLoader->addSubresourceLoader(*this);
        m_origin = m_resource->origin();
        completionHandler(true);
    });
}

bool SubresourceLoader::isSubresourceLoader() const
{
    return true;
}

void SubresourceLoader::willSendRequestInternal(ResourceRequest&& newRequest, const ResourceResponse& redirectResponse, CompletionHandler<void(ResourceRequest&&)>&& completionHandler)
{
    Ref protectedThis { *this };

    if (!newRequest.url().isValid()) {
        SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternal);
        cancel(cannotShowURLError());
        return completionHandler(WTF::move(newRequest));
    }

    if (newRequest.requester() != ResourceRequestRequester::Main) {
        ResourceLoadObserver::singleton().logSubresourceLoading(protect(frame()).get(), newRequest, redirectResponse,
            (isScriptLikeDestination(options().destination) ? ResourceLoadObserver::FetchDestinationIsScriptLike::Yes : ResourceLoadObserver::FetchDestinationIsScriptLike::No));
    }

    auto continueWillSendRequest = [this, protectedThis = Ref { *this }, redirectResponse] (CompletionHandler<void(ResourceRequest&&)>&& completionHandler, ResourceRequest&& newRequest) mutable {
        if (newRequest.isNull() || reachedTerminalState()) {
            if (newRequest.isNull())
        SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalCancelledInvalidNewRequest);
            else
                SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalCancelledTerminalState);
            return completionHandler(WTF::move(newRequest));
        }

        ResourceLoader::willSendRequestInternal(WTF::move(newRequest), redirectResponse, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), redirectResponse] (ResourceRequest&& request) mutable {
            tracePoint(SubresourceLoadWillStart, identifier() ? identifier()->toUInt64() : 0, PAGE_ID, FRAME_ID);

            if (reachedTerminalState()) {
                SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalTerminalStateCallingCompletionHandler);
                return completionHandler(WTF::move(request));
            }

            if (request.isNull()) {
                SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalCancelledInvalidRequest);
                cancel();
                return completionHandler(WTF::move(request));
            }

            if (m_resource->type() == CachedResource::Type::MainResource && !redirectResponse.isNull()) {
                if (redirectsMainFrameToUncheckedSite(request))
                    return checkNavigationPolicyForRuleListRedirect(WTF::move(request), WTF::move(completionHandler));

                protect(documentLoader())->willContinueMainResourceLoadAfterRedirect(request);
            }

            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadFinished);
            completionHandler(WTF::move(request));
        });
    };

    ASSERT(!newRequest.isNull());
    if (!redirectResponse.isNull()) {
        RefPtr resource = m_resource;
        if (options().redirect != FetchOptions::Redirect::Follow) {
            if (options().redirect == FetchOptions::Redirect::Error) {
                ResourceError error { errorDomainWebKitInternal, 0, request().url(), makeString("Not allowed to follow a redirection while loading "_s, protect(request().url().string())), ResourceError::Type::AccessControl };

                if (RefPtr frame = m_frame; frame && frame->document())
                    protect(frame->document())->addConsoleMessage(MessageSource::Security, MessageLevel::Error, error.localizedDescription());

                SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCancelledRedirectNotAllowed);

                cancel(error);
                return completionHandler(WTF::move(newRequest));
            }

            ResourceResponse opaqueRedirectedResponse = redirectResponse;
            opaqueRedirectedResponse.setType(ResourceResponse::Type::Opaqueredirect);
            opaqueRedirectedResponse.setTainting(ResourceResponse::Tainting::Opaqueredirect);
            resource->responseReceived(WTF::move(opaqueRedirectedResponse));
            if (reachedTerminalState()) {
                SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalReachedTerminalState);
                return completionHandler(WTF::move(newRequest));
            }

            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCompleted);

            NetworkLoadMetrics emptyMetrics;
            didFinishLoading(emptyMetrics);
            return completionHandler(WTF::move(newRequest));
        }

        if (m_redirectCount++ >= options().remainingRedirectCount) {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCancelledTooManyRedirects);
            cancel(ResourceError(String(), 0, request().url(), "Too many redirections"_s, ResourceError::Type::General));
            return completionHandler(WTF::move(newRequest));
        }

        // FIXME: Ideally we'd fail any non-HTTP(S) URL. See also ResourceLoader.
        if (newRequest.url().protocolIsData() && m_resource->type() != CachedResource::Type::MainResource) {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCancelledDataURL);
            cancel(ResourceError(String(), 0, request().url(), "Not allowed to redirect due to its scheme"_s, ResourceError::Type::General));
            return completionHandler(WTF::move(newRequest));
        }

        // CachedResources are keyed off their original request URL.
        // Requesting the same original URL a second time can redirect to a unique second resource.
        // Therefore, if a redirect to a different destination URL occurs, we should no longer consider this a revalidation of the first resource.
        // Doing so would have us reusing the resource from the first request if the second request's revalidation succeeds.
        RefPtr frame = m_frame;
        if (newRequest.isConditional() && resource->resourceToRevalidate() && newRequest.url() != protect(resource->resourceToRevalidate())->response().url()) {
            newRequest.makeUnconditional();
            MemoryCache::singleton().revalidationFailed(*resource);
            if (frame && frame->page())
                protect(protect(frame->page())->diagnosticLoggingClient())->logDiagnosticMessageWithResult(DiagnosticLoggingKeys::cachedResourceRevalidationKey(), emptyString(), DiagnosticLoggingResultFail, ShouldSample::Yes);
        }

        RefPtr documentLoader = this->documentLoader();
        Ref originalOrigin = SecurityOrigin::create(redirectResponse.url());
        Ref cachedResourceLoader = documentLoader->cachedResourceLoader();
        m_site = CachedResourceLoader::computeFetchMetadataSiteAfterRedirection(newRequest, m_resource->type(), options().mode, originalOrigin.get(), m_site, frame && frame->isMainFrame() && documentLoader->isRequestFromClientOrUserInput());

        if (!cachedResourceLoader->updateRequestAfterRedirection(resource->type(), newRequest, options(), m_site, originalRequest().url(), redirectResponse.url())) {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCancelledCannotRequestAfterRedirection);
            cancel(ResourceError { String(), 0, request().url(), "Redirect was not allowed"_s, ResourceError::Type::AccessControl });
            return completionHandler(WTF::move(newRequest));
        }

        if (!isPortAllowed(newRequest.url())) {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCancelledAfterUsingBlockedPort);
            if (RefPtr frame = m_frame)
                FrameLoader::reportBlockedLoadFailed(*frame, newRequest.url());
            if (frameLoader())
                cancel(frameLoader()->blockedError(newRequest));
            return completionHandler(WTF::move(newRequest));
        }

        auto accessControlCheckResult = checkRedirectionCrossOriginAccessControl(request(), redirectResponse, newRequest);
        if (!accessControlCheckResult) {
            auto errorMessage = makeString("Cross-origin redirection to "_s, protect(newRequest.url().string()), " denied by Cross-Origin Resource Sharing policy: "_s, accessControlCheckResult.error());
            if (RefPtr frame = m_frame; frame && frame->document())
                protect(frame->document())->addConsoleMessage(MessageSource::Security, MessageLevel::Error, errorMessage);
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCancelledAfterRedirectDeniedByCorsPolicy);
            cancel(ResourceError(String(), 0, request().url(), errorMessage, ResourceError::Type::AccessControl));
            return completionHandler(WTF::move(newRequest));
        }

        if (resource->isImage() && cachedResourceLoader->shouldDeferImageLoad(newRequest.url())) {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceLoadCancelledAfterImageBeingDeferred);
            cancel();
            return completionHandler(WTF::move(newRequest));
        }
        resource->redirectReceived(WTF::move(newRequest), redirectResponse, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), continueWillSendRequest = WTF::move(continueWillSendRequest)] (ResourceRequest&& request) mutable {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillSendRequestInternalResourceDoneNotifyingClients);
            continueWillSendRequest(WTF::move(completionHandler), WTF::move(request));
        });
        return;
    }

    continueWillSendRequest(WTF::move(completionHandler), WTF::move(newRequest));
}

bool SubresourceLoader::redirectsMainFrameToUncheckedSite(const ResourceRequest& request) const
{
    RefPtr frame = m_frame;
    if (!frame || !frame->isMainFrame() || !request.url().protocolIsInHTTPFamily())
        return false;

    return RegistrableDomain { request.url() } != RegistrableDomain { protect(documentLoader())->lastCheckedRequest().url() };
}

// A content rule list moved the load after the navigation policy check. Check it as another redirect, without applying the rules again.
void SubresourceLoader::checkNavigationPolicyForRuleListRedirect(ResourceRequest&& request, CompletionHandler<void(ResourceRequest&&)>&& completionHandler)
{
    auto redirectResponse = ResourceResponse::syntheticRedirectResponse(protect(documentLoader())->lastCheckedRequest().url(), request.url());
    protect(m_resource)->redirectReceived(WTF::move(request), redirectResponse, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](ResourceRequest&& request) mutable {
        if (reachedTerminalState())
            return completionHandler(WTF::move(request));

        if (request.isNull()) {
            cancel();
            return completionHandler(WTF::move(request));
        }

        protect(documentLoader())->willContinueMainResourceLoadAfterRedirect(request);
        completionHandler(WTF::move(request));
    });
}

void SubresourceLoader::didSendData(unsigned long long bytesSent, unsigned long long totalBytesToBeSent)
{
    ASSERT(m_state == Initialized);
    Ref protectedThis { *this };
    protect(cachedResource())->didSendData(bytesSent, totalBytesToBeSent);
}

#if USE(QUICK_LOOK)

bool SubresourceLoader::shouldCreatePreviewLoaderForResponse(const ResourceResponse& response) const
{
    if (m_resource->type() != CachedResource::Type::MainResource)
        return false;

    if (m_previewLoader)
        return false;

    return PreviewConverter::supportsMIMEType(response.mimeType());
}

void SubresourceLoader::didReceivePreviewResponse(ResourceResponse&& response)
{
    ASSERT(m_state == Initialized);
    ASSERT(!response.isNull());
    ASSERT(m_resource);
    ResourceLoader::didReceivePreviewResponse(ResourceResponse { response });
    protect(cachedResource())->previewResponseReceived(WTF::move(response));
}

#endif

static void requireScriptTrackingPrivacyProtectionsForCNAMEChainIfNeeded(CachedResource& resource, const ResourceResponse& response, LocalFrame& frame)
{
    if (response.resolvedCNAMEChain().isEmpty() || resource.type() != CachedResource::Type::Script)
        return;

    Ref script = downcast<CachedScript>(resource);
    if (script->requiresPrivacyProtections())
        return;

    RefPtr page = frame.page();
    if (!page || !page->requiresScriptTrackingPrivacyProtections(response.resolvedCNAMEChain()))
        return;

    script->setRequiresPrivacyProtections();
    if (RefPtr resourceToRevalidate = resource.resourceToRevalidate()) {
        if (RefPtr scriptToRevalidate = dynamicDowncast<CachedScript>(*resourceToRevalidate))
            scriptToRevalidate->setRequiresPrivacyProtections();
    }
}

static bool isLocationURLFailure(const ResourceResponse& response)
{
    auto locationString = response.httpHeaderField(HTTPHeaderName::Location);
    return !locationString.isNull() && locationString.isEmpty();
}

void SubresourceLoader::didReceiveResponse(ResourceResponse&& response, CompletionHandler<void()>&& policyCompletionHandler)
{
    ASSERT(!response.isNull());
    ASSERT(m_state == Initialized);

    CompletionHandlerCallingScope completionHandlerCaller(WTF::move(policyCompletionHandler));

    if (response.containsInvalidHTTPHeaders()) {
        didFail(badResponseHeadersError(request().url()));
        return;
    }

#if USE(QUICK_LOOK)
    if (shouldCreatePreviewLoaderForResponse(response)) {
        lazyInitialize(m_previewLoader, LegacyPreviewLoader::create(*this, response));
        if (m_previewLoader->didReceiveResponse(response))
            return;
    }
#endif
    // Implementing step 10 of https://fetch.spec.whatwg.org/#main-fetch for service worker responses.
    if (response.source() == ResourceResponse::Source::ServiceWorker && response.url() != request().url()) {
        Ref loader = documentLoader()->cachedResourceLoader();
        if (!loader->allowedByContentSecurityPolicy(m_resource->type(), response.url(), options(), ContentSecurityPolicy::RedirectResponseReceived::Yes)) {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidReceiveResponseCancelingLoadBlockedByContentPolicy);
            cancel(ResourceError({ }, 0, response.url(), { }, ResourceError::Type::General));
            return;
        }
    }

    // Implementing step 20 of https://fetch.spec.whatwg.org/#concept-main-fetch.
    if (auto error = validateRangeRequestedFlag(request(), response)) {
        SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidReceiveResponseCancelingLoadReceivedUnexpectedRangeResponse);
        cancel(WTF::move(*error));
        return;
    }

    // We want redirect responses to be processed through willSendRequestInternal. Exceptions are
    // redirection with no or empty Location headers and fetch in manual redirect mode. Or in rare circumstances,
    // cases of too many redirects from CFNetwork (<rdar://problem/30610988>).
#if !PLATFORM(COCOA)
    ASSERT(!response.isRedirection() || response.httpHeaderField(HTTPHeaderName::Location).isEmpty() || response.type() == ResourceResponse::Type::Opaqueredirect);
#endif

    // Reference the object in this method since the additional processing can do
    // anything including removing the last reference to this object; one example of this is 3266216.
    Ref protectedThis { *this };

    if (shouldIncludeCertificateInfo())
        response.includeCertificateInfo();

    RefPtr resource = m_resource;
    if (!resource) {
        ASSERT_NOT_REACHED();
        RELEASE_LOG_FAULT(Loading, "Resource was unexpectedly null in SubresourceLoader::didReceiveResponse");
    }

    RefPtr frame = m_frame;
    if (resource && frame)
        requireScriptTrackingPrivacyProtectionsForCNAMEChainIfNeeded(*resource, response, *frame);

    if (resource && resource->resourceToRevalidate()) {
        if (response.httpStatusCode() == httpStatus304NotModified) {
            // Existing resource is ok, just use it updating the expiration time.
            RefPtr revalidatedResource = resource->resourceToRevalidate();
            ResourceResponse revalidationResponse = response;
            revalidationResponse.setSource(ResourceResponse::Source::MemoryCacheAfterValidation);
            // A 304 response omits (or cannot change) the cached representation's Content-Type,
            // and platform networking layers may sniff a bodyless 304 as text/plain. Carry the
            // revalidated resource's MIME type so clients such as Web Inspector see the true type.
            if (String revalidatedMIMEType = revalidatedResource->response().mimeType(); !revalidatedMIMEType.isEmpty())
                revalidationResponse.setMimeType(WTF::move(revalidatedMIMEType));
            resource->setResponse(ResourceResponse { revalidationResponse });
            MemoryCache::singleton().revalidationSucceeded(*resource, resource->response());
            if (frame && frame->page())
                protect(protect(frame->page())->diagnosticLoggingClient())->logDiagnosticMessageWithResult(DiagnosticLoggingKeys::cachedResourceRevalidationKey(), emptyString(), DiagnosticLoggingResultPass, ShouldSample::Yes);
            if (!reachedTerminalState())
                ResourceLoader::didReceiveResponse(WTF::move(revalidationResponse), [completionHandlerCaller = WTF::move(completionHandlerCaller)] { });
            return;
        }
        // Did not get 304 response, continue as a regular resource load.
        MemoryCache::singleton().revalidationFailed(*resource);
        if (frame && frame->page())
            protect(protect(frame->page())->diagnosticLoggingClient())->logDiagnosticMessageWithResult(DiagnosticLoggingKeys::cachedResourceRevalidationKey(), emptyString(), DiagnosticLoggingResultFail, ShouldSample::Yes);
    }

    auto accessControlCheckResult = checkResponseCrossOriginAccessControl(response);
    if (!accessControlCheckResult) {
        if (frame && frame->document())
            protect(frame->document())->addConsoleMessage(MessageSource::Security, MessageLevel::Error, accessControlCheckResult.error());
        SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidReceiveResponseCancelingLoadBecauseOfCrossOriginAccessControl);
        cancel(ResourceError(String(), 0, request().url(), accessControlCheckResult.error(), ResourceError::Type::AccessControl));
        return;
    }

    if (response.isRedirection()) {
        if (options().redirect == FetchOptions::Redirect::Follow && isLocationURLFailure(response)) {
            // Implementing https://fetch.spec.whatwg.org/#concept-http-redirect-fetch step 5
            cancel();
            return;
        }
        if (options().redirect == FetchOptions::Redirect::Manual) {
            ResourceResponse opaqueRedirectedResponse = response;
            opaqueRedirectedResponse.setType(ResourceResponse::Type::Opaqueredirect);
            opaqueRedirectedResponse.setTainting(ResourceResponse::Tainting::Opaqueredirect);
            if (resource)
                resource->responseReceived(ResourceResponse { opaqueRedirectedResponse });
            if (!reachedTerminalState())
                ResourceLoader::didReceiveResponse(WTF::move(opaqueRedirectedResponse), [completionHandlerCaller = WTF::move(completionHandlerCaller)] { });
            return;
        }
    }

    if (m_loadingMultipartContent) {
        if (!m_previousPartResponse.isNull()) {
            if (resource) {
                resource->responseReceived(WTF::move(m_previousPartResponse));
                // The resource data will change as the next part is loaded, so we need to make a copy.
                resource->finishLoading(protect(resourceData())->copy().ptr(), { });
            }
        }
        clearResourceData();
        m_previousPartResponse = response;
        // Since a subresource loader does not load multipart sections progressively, data was delivered to the loader all at once.
        // After the first multipart section is complete, signal to delegates that this load is "finished"
        NetworkLoadMetrics emptyMetrics;
        protect(documentLoader())->subresourceLoaderFinishedLoadingOnePart(*this);
        didFinishLoadingOnePart(emptyMetrics);
    } else {
        if (resource)
            resource->responseReceived(ResourceResponse { response });
    }
    if (reachedTerminalState())
        return;

    bool isResponseMultipart = response.isMultipart();
    // https://wicg.github.io/nav-speculation/prefetch.html#clear-prefetch-cache
    if (frame && frame->settings().clearSiteDataHTTPHeaderEnabled()) {
        auto clearSiteDataValues = parseClearSiteDataHeader(response);
        if (clearSiteDataValues.containsAny({ ClearSiteDataValue::Cache, ClearSiteDataValue::PrefetchCache })) {
            Ref origin = SecurityOrigin::create(response.url());
            frame->loader().documentPrefetcher().clearPrefetchedResourcesForOrigin(origin);
        }
    }

    ResourceLoader::didReceiveResponse(WTF::move(response), [this, protectedThis = Ref { *this }, isResponseMultipart, completionHandlerCaller = WTF::move(completionHandlerCaller)]() mutable {
        if (reachedTerminalState())
            return;

        RefPtr resource = m_resource;
        // FIXME: Main resources have a different set of rules for multipart than images do.
        // Hopefully we can merge those 2 paths.
        if (isResponseMultipart && resource && resource->type() != CachedResource::Type::MainResource) {
            // Each part is handed over as it arrives, before the body has been fully read and checked.
            if (!options().integrity.isEmpty()) {
                SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidReceiveResponseCancelingLoadBecauseOfMultipartWithIntegrity);
                cancel(ResourceError { errorDomainWebKitInternal, 0, request().url(), makeString("Cannot load "_s, request().url().stringCenterEllipsizedToLength(), ". Integrity metadata cannot be checked for a multipart response."_s), ResourceError::Type::AccessControl });
                return;
            }

            m_loadingMultipartContent = true;

            // We don't count multiParts in a CachedResourceLoader's request count
            m_requestCountTracker = std::nullopt;
            if (!resource->isImage()) {
                SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidReceiveResponseCancelingLoadBecauseOfMultipartNonImage);
                cancel();
                return;
            }
        }

        if (responseHasHTTPStatusCodeError()) {
            m_loadTiming.markEndTime();
            auto* metrics = this->response().deprecatedNetworkLoadMetricsOrNull();
            reportResourceTiming(metrics ? *metrics : NetworkLoadMetrics::emptyMetrics());

            m_state = Finishing;
            resource->error(CachedResource::LoadError);
            cancel();
        }

        if (m_inAsyncResponsePolicyCheck)
            m_policyForResponseCompletionHandler = completionHandlerCaller.release();
    });
}

void SubresourceLoader::didReceiveResponsePolicy()
{
    ASSERT(m_inAsyncResponsePolicyCheck);
    m_inAsyncResponsePolicyCheck = false;
    if (auto completionHandler = WTF::move(m_policyForResponseCompletionHandler))
        completionHandler();
}

void SubresourceLoader::didReceiveBuffer(const FragmentedSharedBuffer& buffer, long long encodedDataLength, DataPayloadType dataPayloadType)
{
#if USE(QUICK_LOOK)
    if (m_previewLoader && m_previewLoader->didReceiveData(buffer.makeContiguous()))
        return;
#endif

    RefPtr resource = m_resource;
    ASSERT(resource);

    if (resource->response().httpStatusCode() >= httpStatus400BadRequest && !resource->shouldIgnoreHTTPStatusCodeErrors())
        return;
    ASSERT(!resource->resourceToRevalidate());
    ASSERT(!resource->errorOccurred());
    ASSERT(m_state == Initialized);
    // Reference the object in this method since the additional processing can do
    // anything including removing the last reference to this object; one example of this is 3266216.
    Ref protectedThis { *this };

    ResourceLoader::didReceiveBuffer(buffer, encodedDataLength, dataPayloadType);

    // With integrity metadata, the body is handed over once it has been fully read and checked, in didFinishLoading().
    if (!options().integrity.isEmpty())
        return;

    if (!m_loadingMultipartContent) {
        if (RefPtr resourceData = this->resourceData())
            resource->updateBuffer(*resourceData);
        else
            resource->updateData(buffer.makeContiguous());
    }
}

bool SubresourceLoader::responseHasHTTPStatusCodeError() const
{
    RefPtr resource = m_resource;
    if (resource->response().httpStatusCode() < httpStatus400BadRequest || resource->shouldIgnoreHTTPStatusCodeErrors())
        return false;
    return true;
}

static void logResourceLoaded(LocalFrame* frame, CachedResource::Type type)
{
    if (!frame || !frame->page())
        return;

    String resourceType;
    switch (type) {
    case CachedResource::Type::MainResource:
        resourceType = DiagnosticLoggingKeys::mainResourceKey();
        break;
    case CachedResource::Type::ImageResource:
        resourceType = DiagnosticLoggingKeys::imageKey();
        break;
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
#endif
    case CachedResource::Type::CSSStyleSheet:
        resourceType = DiagnosticLoggingKeys::styleSheetKey();
        break;
    case CachedResource::Type::Text:
    case CachedResource::Type::JSON:
    case CachedResource::Type::Script:
        resourceType = DiagnosticLoggingKeys::scriptKey();
        break;
    case CachedResource::Type::FontResource:
    case CachedResource::Type::SVGFontResource:
        resourceType = DiagnosticLoggingKeys::fontKey();
        break;
    case CachedResource::Type::Beacon:
    case CachedResource::Type::Ping:
    case CachedResource::Type::MediaResource:
#if ENABLE(MODEL_ELEMENT)
    case CachedResource::Type::EnvironmentMapResource:
    case CachedResource::Type::ModelResource:
#endif
    case CachedResource::Type::Icon:
    case CachedResource::Type::RawResource:
        resourceType = DiagnosticLoggingKeys::rawKey();
        break;
    case CachedResource::Type::SVGDocumentResource:
        resourceType = DiagnosticLoggingKeys::svgDocumentKey();
        break;
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
        resourceType = DiagnosticLoggingKeys::applicationManifestKey();
        break;
#endif
    case CachedResource::Type::LinkPrefetch:
    case CachedResource::Type::MainResourcePrefetch:
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
#endif
        resourceType = DiagnosticLoggingKeys::otherKey();
        break;
    }
    
    protect(protect(frame->page())->diagnosticLoggingClient())->logDiagnosticMessage(DiagnosticLoggingKeys::resourceLoadedKey(), resourceType, ShouldSample::Yes);
}

std::expected<void, String> SubresourceLoader::checkResponseCrossOriginAccessControl(const ResourceResponse& response)
{
    if (!m_resource->isCrossOrigin() || options().mode != FetchOptions::Mode::Cors)
        return { };

    if (platformStrategies()->loaderStrategy()->havePerformedSecurityChecks(response)
        && response.source() != ResourceResponse::Source::Unknown
        && response.tainting() == ResourceResponse::Tainting::Basic)
        return { };

    if (response.source() == ResourceResponse::Source::ServiceWorker) {
        if (response.tainting() == ResourceResponse::Tainting::Opaque) {
            // FIXME: This should have an error message.
            return makeUnexpected(String());
        }
        return { };
    }

    ASSERT(m_origin);

    return passesAccessControlCheck(response, options().credentials == FetchOptions::Credentials::Include ? StoredCredentialsPolicy::Use : StoredCredentialsPolicy::DoNotUse, *protect(m_origin), &CrossOriginAccessControlCheckDisabler::singleton());
}

std::expected<void, String> SubresourceLoader::checkRedirectionCrossOriginAccessControl(const ResourceRequest& previousRequest, const ResourceResponse& redirectResponse, ResourceRequest& newRequest)
{
    bool crossOriginFlag = m_resource->isCrossOrigin();
    bool isNextRequestCrossOrigin = m_origin && !protect(m_origin)->canRequest(newRequest.url(), OriginAccessPatternsForWebProcess::singleton());

    if (isNextRequestCrossOrigin)
        cachedResource()->setCrossOrigin();
    bool newCrossOriginFlag = m_resource->isCrossOrigin();

    ASSERT(options().mode != FetchOptions::Mode::SameOrigin || !newCrossOriginFlag);

    // Implementing https://fetch.spec.whatwg.org/#concept-http-redirect-fetch step 7 & 8.
    if (options().mode == FetchOptions::Mode::Cors) {
        if (newCrossOriginFlag) {
            auto locationString = redirectResponse.httpHeaderField(HTTPHeaderName::Location);
            String errorMessage = validateCrossOriginRedirectionURL(URL(redirectResponse.url(), locationString.impl()));
            if (!errorMessage.isNull())
                return makeUnexpected(WTF::move(errorMessage));
        }

        ASSERT(m_origin);
        if (crossOriginFlag) {
            auto accessControlCheckResult = passesAccessControlCheck(redirectResponse, options().storedCredentialsPolicy, *protect(m_origin), &CrossOriginAccessControlCheckDisabler::singleton());
            if (!accessControlCheckResult)
                return accessControlCheckResult;
        }
    }

    bool redirectingToNewOrigin = false;
    if (newCrossOriginFlag) {
        if (!crossOriginFlag && isNextRequestCrossOrigin)
            redirectingToNewOrigin = true;
        else
            redirectingToNewOrigin = !protocolHostAndPortAreEqual(previousRequest.url(), newRequest.url());
    }

    // Implementing https://fetch.spec.whatwg.org/#concept-http-redirect-fetch step 10.
    if (crossOriginFlag && redirectingToNewOrigin)
        m_origin = SecurityOrigin::createOpaque();

    newRequest.redirectAsGETIfNeeded(previousRequest, redirectResponse);

    // Implementing https://fetch.spec.whatwg.org/#concept-http-redirect-fetch step 14.
    updateReferrerPolicy(redirectResponse.httpHeaderField(HTTPHeaderName::ReferrerPolicy));

    // Implementing https://fetch.spec.whatwg.org/#concept-http-redirect-fetch step 22, which runs main fetch again. That updates
    // the request's response tainting, and https://fetch.spec.whatwg.org/#http-network-or-cache-fetch step 8.3 then recomputes
    // includeCredentials. Like the initial request, this only ever restricts the stored credentials policy.
    if (options().storedCredentialsPolicy == StoredCredentialsPolicy::Use) {
        auto responseTainting = !newCrossOriginFlag ? ResourceResponse::Tainting::Basic : options().mode == FetchOptions::Mode::Cors ? ResourceResponse::Tainting::Cors : ResourceResponse::Tainting::Opaque;
        if (storedCredentialsPolicyForCredentialsMode(options().credentials, responseTainting) == StoredCredentialsPolicy::DoNotUse) {
            setStoredCredentialsPolicy(StoredCredentialsPolicy::DoNotUse);
            newRequest.setAllowCookies(false);
        }
    }

    if (options().mode == FetchOptions::Mode::Cors && redirectingToNewOrigin) {
        cleanHTTPRequestHeadersForAccessControl(newRequest, options().httpHeadersToKeep);
        updateRequestForAccessControl(newRequest, *protect(m_origin), options().storedCredentialsPolicy);
    }

    updateRequestReferrer(newRequest, referrerPolicy(), URL { previousRequest.httpReferrer().releaseImpl() }, OriginAccessPatternsForWebProcess::singleton());

    FrameLoader::addHTTPOriginIfNeeded(newRequest, m_origin ? protect(m_origin)->toString() : String());

    return { };
}

void SubresourceLoader::updateReferrerPolicy(const String& referrerPolicyValue)
{
    if (auto referrerPolicy = parseReferrerPolicy(referrerPolicyValue, ReferrerPolicySource::HTTPHeader)) {
        ASSERT(*referrerPolicy != ReferrerPolicy::EmptyString);
        setReferrerPolicy(*referrerPolicy);
    }
}

void SubresourceLoader::didFinishLoading(const NetworkLoadMetrics& networkLoadMetrics)
{
    SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidFinishLoading);

#if USE(QUICK_LOOK)
    if (m_previewLoader && m_previewLoader->didFinishLoading())
        return;
#endif

    if (m_state != Initialized)
        return;

    Ref protectedThis { *this };

    ASSERT(!reachedTerminalState());
    RefPtr resource = m_resource;
    if (!resource)
        return;

    ASSERT(!resource->resourceToRevalidate());

    if (!options().integrity.isEmpty()) {
        ASSERT(options().dataBufferingPolicy == DataBufferingPolicy::BufferData);
        if (auto error = checkResponseBodyIntegrity(resource->response(), resource->responseTainting(), options().destination, protect(resourceData()).get(), options().integrity)) {
            SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidFinishLoadingFailedIntegrityCheck);
            didFail(*error);
            return;
        }
    }

    // FIXME (129394): We should cancel the load when a decode error occurs instead of continuing the load to completion.
    ASSERT(!resource->errorOccurred() || resource->status() == CachedResource::DecodeError || !resource->isLoading());
    LOG_WITH_STREAM(ResourceLoading, stream << "Received '"_s << resource->url().string() << "'."_s);
    logResourceLoaded(protect(frame()).get(), resource->type());

    m_loadTiming.markEndTime();

    if (networkLoadMetrics.isComplete())
        reportResourceTiming(networkLoadMetrics);
    else {
        // This is the legacy path for platforms (and ResourceHandle paths) that do not provide
        // complete load metrics in didFinishLoad. In those cases, fall back to the possibility
        // that they populated partial load timing information on the ResourceResponse.
        const auto* timing = resource->response().deprecatedNetworkLoadMetricsOrNull();
        reportResourceTiming(timing ? *timing : NetworkLoadMetrics::emptyMetrics());
    }

    if (resource->type() != CachedResource::Type::MainResource)
        tracePoint(SubresourceLoadDidEnd, identifier() ? identifier()->toUInt64() : 0);

    m_state = Finishing;
    if (m_loadingMultipartContent && !m_previousPartResponse.isNull())
        resource->responseReceived(ResourceResponse { m_previousPartResponse });
    resource->finishLoading(protect(resourceData()).get(), networkLoadMetrics);

    if (wasCancelled()) {
        SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidFinishLoadingCanceled);
        return;
    }

    resource->finish();
    ASSERT(!reachedTerminalState());
    didFinishLoadingOnePart(networkLoadMetrics);
    notifyDone(LoadCompletionType::Finish);

    if (reachedTerminalState()) {
        SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidFinishLoadingReachedTerminalState);
        return;
    }
    releaseResources();
}

#if USE(QUICK_LOOK)
void SubresourceLoader::didFinishQuickLookLoading(URL&& temporaryQuickLookFileURL)
{
    if (m_previewLoader)
        m_previewLoader->didFinishQuickLookLoading(WTF::move(temporaryQuickLookFileURL));
}
#endif

void SubresourceLoader::didFail(const ResourceError& error)
{
    SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderDidFail, static_cast<int>(error.type()), error.errorCode());

#if USE(QUICK_LOOK)
    if (m_previewLoader)
        m_previewLoader->didFail();
#endif

    if (m_state != Initialized)
        return;

    ASSERT(!reachedTerminalState());
    RefPtr resource = m_resource;
    LOG_WITH_STREAM(ResourceLoading, stream << "Failed to load '"_s << resource->url().string() << "'."_s);

    RefPtr frame = m_frame;
    if (frame && frame->document() && error.isAccessControl() && error.domain() != InspectorNetworkAgent::errorDomain() && resource->type() != CachedResource::Type::Ping)
        protect(frame->document())->addConsoleMessage(MessageSource::Security, MessageLevel::Error, error.localizedDescription());

    Ref protectedThis { *this };
    m_state = Finishing;

    if (resource->type() != CachedResource::Type::MainResource)
        tracePoint(SubresourceLoadDidEnd, identifier() ? identifier()->toUInt64() : 0);

    if (resource->resourceToRevalidate())
        MemoryCache::singleton().revalidationFailed(*resource);
    resource->setResourceError(error);
    if (!resource->isPreloaded())
        MemoryCache::singleton().remove(*resource);
    resource->error(CachedResource::LoadError);
    cleanupForError(error);
    notifyDone(LoadCompletionType::Cancel);
    if (reachedTerminalState())
        return;
    releaseResources();
}

void SubresourceLoader::willCancel(const ResourceError& error)
{
    SUBRESOURCELOADER_RELEASE_LOG(SubResourceLoaderWillCancel, static_cast<int>(error.type()), error.errorCode());

#if PLATFORM(IOS_FAMILY)
    // Since we defer initialization to scheduling time on iOS but
    // CachedResourceLoader stores resources in the memory cache immediately,
    // m_resource might be cached despite its loader not being initialized.
    if (m_state != Initialized && m_state != Uninitialized)
#else
    if (m_state != Initialized)
#endif
        return;

    ASSERT(!reachedTerminalState());

    Ref protectedThis { *this };
    RefPtr resource = m_resource;
    LOG_WITH_STREAM(ResourceLoading, stream << "Cancelled load of '"_s << resource->url().string() << "'."_s);

#if PLATFORM(IOS_FAMILY)
    m_state = m_state == Uninitialized ? CancelledWhileInitializing : Finishing;
#else
    m_state = Finishing;
#endif
    Ref memoryCache = MemoryCache::singleton();
    if (resource->resourceToRevalidate())
        memoryCache->revalidationFailed(*resource);
    resource->setResourceError(error);
    memoryCache->remove(*resource);
}

void SubresourceLoader::didCancel(LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess)
{
    if (m_state == Uninitialized || reachedTerminalState())
        return;

    RefPtr resource = m_resource;
    ASSERT(resource);

    if (resource->type() != CachedResource::Type::MainResource)
        tracePoint(SubresourceLoadDidEnd, identifier() ? identifier()->toUInt64() : 0);

    resource->cancelLoad(loadWillContinueInAnotherProcess);
    notifyDone(LoadCompletionType::Cancel);
}

void SubresourceLoader::notifyDone(LoadCompletionType type)
{
    if (reachedTerminalState())
        return;

    m_requestCountTracker = std::nullopt;
    bool shouldPerformPostLoadActions = true;
#if PLATFORM(IOS_FAMILY)
    if (m_state == CancelledWhileInitializing)
        shouldPerformPostLoadActions = false;
#endif
    if (RefPtr documentLoader = this->documentLoader())
        protect(documentLoader->cachedResourceLoader())->loadDone(type, shouldPerformPostLoadActions);
    else
        SUBRESOURCELOADER_RELEASE_LOG_ERROR("notifyDone: document loader is null. Could not call loadDone()");

    if (reachedTerminalState())
        return;
    if (RefPtr documentLoader = this->documentLoader())
        documentLoader->removeSubresourceLoader(type, *this);
    else
        SUBRESOURCELOADER_RELEASE_LOG_ERROR("notifyDone: document loader is null. Could not call removeSubresourceLoader()");
}

void SubresourceLoader::releaseResources()
{
    ASSERT(!reachedTerminalState());
    m_requestCountTracker = std::nullopt;
#if PLATFORM(IOS_FAMILY)
    if (m_state != Uninitialized && m_state != CancelledWhileInitializing)
#else
    if (m_state != Uninitialized)
#endif
        protect(cachedResource())->clearLoader();
    m_resource = nullptr;
    ResourceLoader::releaseResources();
}

void SubresourceLoader::reportResourceTiming(const NetworkLoadMetrics& networkLoadMetrics)
{
    RefPtr resource = m_resource;
    ASSERT(resource);
    if (!resource || !ResourceTimingInformation::shouldAddResourceTiming(*resource))
        return;

    RefPtr documentLoader = this->documentLoader();
    RefPtr document = documentLoader->cachedResourceLoader().document();
    if (!document)
        return;

    Ref origin = m_origin ? *m_origin : document->securityOrigin();
    auto resourceTiming = ResourceTiming::fromLoad(*resource, resource->resourceRequest().url(), resource->initiatorType(), m_loadTiming, networkLoadMetrics, origin);

    // Worker resources loaded here are all CachedRawResources loaded through WorkerThreadableLoader.
    // Pass the ResourceTiming information on so that WorkerThreadableLoader may add them to the
    // Worker's Performance object.
    if (options().initiatorContext == InitiatorContext::Worker) {
        ASSERT(m_origin);
        downcast<CachedRawResource>(*resource).finishedTimingForWorkerLoad(WTF::move(resourceTiming));
        return;
    }

    ASSERT(options().initiatorContext == InitiatorContext::Document);

    if (resource->type() == CachedResource::Type::MainResource
        && document->frame()
        && documentLoader->shouldReportResourceTimingToParentFrame()) {
        if (RefPtr remoteParent = dynamicDowncast<RemoteFrame>(document->frame()->tree().parent())) {
            resourceTiming.overrideInitiatorType(document->frame()->ownerElement() ? document->frame()->ownerElement()->localName() : "iframe"_s);
            remoteParent->addResourceTimingFromChild(document->frame()->frameID(), WTF::move(resourceTiming));
            return;
        }
    }

    documentLoader->cachedResourceLoader().resourceTimingInformation().addResourceTiming(*protect(cachedResource()), *document, WTF::move(resourceTiming));
}

const HTTPHeaderMap* SubresourceLoader::originalHeaders() const
{
    return (m_resource && m_resource->originalRequest()) ? &m_resource->originalRequest()->httpHeaderFields() : nullptr;
}

} // namespace WebCore

#undef PAGE_ID
#undef FRAME_ID
#undef SUBRESOURCELOADER_RELEASE_LOG
#undef SUBRESOURCELOADER_RELEASE_LOG_ERROR
