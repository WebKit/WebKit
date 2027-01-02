/*
 * Copyright (C) 2018-2025 Apple Inc. All rights reserved.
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
#include "NetworkLoadChecker.h"

#include "Download.h"
#include "Logging.h"
#include "NetworkCORSPreflightChecker.h"
#include "NetworkContentRuleListManager.h"
#include "NetworkOriginAccessPatterns.h"
#include "NetworkProcess.h"
#include "NetworkResourceLoader.h"
#include "NetworkSchemeRegistry.h"
#include "NetworkSession.h"
#include "WebPageMessages.h"
#include <WebCore/ContentRuleListResults.h>
#include <WebCore/ContentSecurityPolicy.h>
#include <WebCore/CrossOriginAccessControl.h>
#include <WebCore/CrossOriginEmbedderPolicy.h>
#include <WebCore/CrossOriginPreflightResultCache.h>
#include <WebCore/HTTPStatusCodes.h>
#include <WebCore/LegacySchemeRegistry.h>
#include <WebCore/OriginAccessPatterns.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/ResourceLoadInfo.h>
#include <WebCore/TimingAllowOrigin.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

#define LOAD_CHECKER_RELEASE_LOG(fmt, ...) RELEASE_LOG(Network, "%p - NetworkLoadChecker::" fmt, this, ##__VA_ARGS__)
#define LOAD_CHECKER_RELEASE_LOG_WITH_THIS(thisPtr, fmt, ...) RELEASE_LOG(Network, "%p - NetworkLoadChecker::" fmt, thisPtr, ##__VA_ARGS__)

namespace WebKit {

using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(NetworkLoadChecker);

NetworkLoadChecker::NetworkLoadChecker(NetworkResourceLoader* networkResourceLoader, NetworkSchemeRegistry* schemeRegistry, FetchOptions&& options, PAL::SessionID sessionID, std::optional<WebPageProxyIdentifier> webPageProxyID, HTTPHeaderMap&& originalRequestHeaders, URL&& url, DocumentURL&& documentURL, RefPtr<SecurityOrigin>&& sourceOrigin, RefPtr<SecurityOrigin>&& topOrigin, RefPtr<SecurityOrigin>&& parentOrigin, PreflightPolicy preflightPolicy, String&& referrer, bool allowPrivacyProxy, OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections, bool shouldCaptureExtraNetworkLoadMetrics, LoadType requestLoadType)
    : m_options(WTF::move(options))
    , m_allowPrivacyProxy(allowPrivacyProxy)
    , m_advancedPrivacyProtections(advancedPrivacyProtections)
    , m_sessionID(sessionID)
    , m_webPageProxyID(webPageProxyID)
    , m_originalRequestHeaders(WTF::move(originalRequestHeaders))
    , m_url(WTF::move(url))
    , m_documentURL(WTF::move(documentURL))
    , m_origin(WTF::move(sourceOrigin))
    , m_topOrigin(WTF::move(topOrigin))
    , m_parentOrigin(WTF::move(parentOrigin))
    , m_preflightPolicy(preflightPolicy)
    , m_referrer(WTF::move(referrer))
    , m_shouldCaptureExtraNetworkLoadMetrics(shouldCaptureExtraNetworkLoadMetrics)
    , m_requestLoadType(requestLoadType)
    , m_schemeRegistry(schemeRegistry)
    , m_networkResourceLoader(networkResourceLoader)
{
    if (m_requestLoadType == LoadType::MainFrame)
        m_origin = m_topOrigin;

    m_isSameOriginRequest = isSameOrigin(m_url, protect(m_origin));
    switch (options.credentials) {
    case FetchOptions::Credentials::Include:
        m_storedCredentialsPolicy = StoredCredentialsPolicy::Use;
        break;
    case FetchOptions::Credentials::SameOrigin:
        m_storedCredentialsPolicy = m_isSameOriginRequest ? StoredCredentialsPolicy::Use : StoredCredentialsPolicy::DoNotUse;
        break;
    case FetchOptions::Credentials::Omit:
        m_storedCredentialsPolicy = StoredCredentialsPolicy::DoNotUse;
        break;
    }
}

NetworkLoadChecker::~NetworkLoadChecker() = default;

bool NetworkLoadChecker::isSameOrigin(const URL& url, const SecurityOrigin* origin) const
{
    return url.protocolIsData()
        || url.protocolIsBlob()
        || !origin
        || origin->canRequest(url, originAccessPatterns());
}

const WebCore::OriginAccessPatterns& NetworkLoadChecker::originAccessPatterns() const
{
    if (m_networkResourceLoader)
        return m_networkResourceLoader->connectionToWebProcess().originAccessPatterns();
    return WebCore::EmptyOriginAccessPatterns::singleton();
}

void NetworkLoadChecker::check(ResourceRequest&& request, ContentSecurityPolicyClient* client, ValidationHandler&& handler)
{
    ASSERT(!isChecking());

    if (m_shouldCaptureExtraNetworkLoadMetrics)
        m_loadInformation.request = request;

    m_firstRequestHeaders = request.httpHeaderFields();
    checkRequest(WTF::move(request), client, WTF::move(handler));
}

static inline NetworkLoadChecker::RedirectionRequestOrError redirectionError(const ResourceResponse& redirectResponse, String&& errorMessage)
{
    return makeUnexpected(ResourceError { String { }, 0, redirectResponse.url(), WTF::move(errorMessage), ResourceError::Type::AccessControl });
}

void NetworkLoadChecker::checkRedirection(ResourceRequest&& request, ResourceRequest&& redirectRequest, ResourceResponse&& redirectResponse, ContentSecurityPolicyClient* client, RedirectionValidationHandler&& handler)
{
    ASSERT(!isChecking());

    auto error = validateResponse(request, redirectResponse);
    if (!error.isNull()) {
        handler(redirectionError(redirectResponse, makeString("Cross-origin redirection to "_s, protect(redirectRequest.url().string()), " denied by Cross-Origin Resource Sharing policy: "_s, error.localizedDescription())));
        return;
    }

    if (m_options.redirect == FetchOptions::Redirect::Error) {
        handler(redirectionError(redirectResponse, makeString("Not allowed to follow a redirection while loading "_s, protect(redirectResponse.url().string()))));
        return;
    }
    if (m_options.redirect == FetchOptions::Redirect::Manual) {
        handler(RedirectionTriplet { WTF::move(request), WTF::move(redirectRequest), WTF::move(redirectResponse) });
        return;
    }

    // FIXME: We should check that redirections are only HTTP(s) as per fetch spec.
    // See https://github.com/whatwg/fetch/issues/393

    if (m_options.mode == FetchOptions::Mode::Cors && (!m_isSameOriginRequest || !isSameOrigin(request.url(), protect(m_origin)))) {
        auto location = URL(redirectResponse.url(), redirectResponse.httpHeaderField(HTTPHeaderName::Location).impl());
        if (m_schemeRegistry && !m_schemeRegistry->shouldTreatURLSchemeAsCORSEnabled(location.protocol())) {
            handler(redirectionError(redirectResponse, makeString("Cross-origin redirection to "_s, protect(redirectRequest.url().string()), " denied by Cross-Origin Resource Sharing policy: not allowed to follow a cross-origin CORS redirection with non CORS scheme"_s)));
            return;
        }
        if (location.hasCredentials()) {
            handler(redirectionError(redirectResponse, makeString("Cross-origin redirection to "_s, protect(redirectRequest.url().string()), " denied by Cross-Origin Resource Sharing policy: redirection URL "_s, protect(location.string()), " has credentials"_s)));
            return;
        }
    }

    if (++m_redirectCount > maxRedirectCount) {
        handler(redirectionError(redirectResponse, makeString("Load cannot follow more than "_s, maxRedirectCount, " redirections"_s)));
        return;
    }

    if (m_options.mode == FetchOptions::Mode::Navigate)
        appendToNavigationTimingAllowValuesList(redirectResponse);

    if (!isSameOrigin(m_url, protect(m_origin)) && !SecurityOrigin::create(m_url)->isSameOriginAs(SecurityOrigin::create(redirectRequest.url())))
        m_hasCrossOriginRedirectTaint = true;

    m_previousURL = WTF::move(m_url);
    m_url = redirectRequest.url();

    // Strip request-body headers when the redirect converts the method to GET.
    // https://fetch.spec.whatwg.org/#concept-http-redirect-fetch
    auto originalMethod = request.httpMethod();
    if (!equalLettersIgnoringASCIICase(originalMethod, "get"_s) && !equalLettersIgnoringASCIICase(originalMethod, "head"_s)) {
        auto status = redirectResponse.httpStatusCode();
        bool willConvertToGet = (status == httpStatus301MovedPermanently || status == httpStatus302Found)
            ? equalLettersIgnoringASCIICase(originalMethod, "post"_s)
            : status == httpStatus303SeeOther;
        if (willConvertToGet) {
            m_firstRequestHeaders.removeRequestBodyHeaders();
            m_originalRequestHeaders.removeRequestBodyHeaders();
        }
    }

    checkRequest(WTF::move(redirectRequest), client, [handler = WTF::move(handler), request = WTF::move(request), redirectResponse](auto&& result) mutable {
        WTF::switchOn(result,
            [&handler] (ResourceError& error) mutable {
                handler(makeUnexpected(WTF::move(error)));
            },
            [&handler, &request, &redirectResponse] (RedirectionTriplet& triplet) mutable {
                // FIXME: if checkRequest returns a RedirectionTriplet, it means the requested URL has changed and we should update the redirectResponse to match.
                handler(RedirectionTriplet { WTF::move(request), WTF::move(triplet.redirectRequest), WTF::move(redirectResponse) });
            },
            [&handler, &request, &redirectResponse] (ResourceRequest& redirectRequest) mutable {
                handler(RedirectionTriplet { WTF::move(request), WTF::move(redirectRequest), WTF::move(redirectResponse) });
            }
        );
    });
}

static std::optional<ResourceError> performCORPCheck(const CrossOriginEmbedderPolicy& embedderCOEP, const DocumentIsolationPolicy& documentIsolationPolicy, const SecurityOrigin& embedderOrigin, const URL& url, ResourceResponse& response, ForNavigation forNavigation, NetworkResourceLoader* loader, const WebCore::OriginAccessPatterns& patterns)
{
    if (!loader)
        return performCrossOriginResourcePolicyCheck(embedderCOEP, documentIsolationPolicy, embedderOrigin, url, response, IPAddressSpace::Public, forNavigation, patterns, nullptr);
    CORPViolationReportContext reportContext { *loader, loader->contextURLForReport(), loader->parameters().options.destination, loader->firstResponseURL() };
    return performCrossOriginResourcePolicyCheck(embedderCOEP, documentIsolationPolicy, embedderOrigin, url, response, loader->parameters().clientAddressSpace, forNavigation, patterns, &reportContext);
}

ResourceError NetworkLoadChecker::validateResponse(const ResourceRequest& request, ResourceResponse& response)
{
    if (response.containsInvalidHTTPHeaders())
        return badResponseHeadersError(request.url());

    auto scope = makeScopeExit([this, protectedThis = Ref { *this }, &response] {
        if (!checkTAO(response)) {
            if (auto metrics = response.takeNetworkLoadMetrics()) {
                metrics->failsTAOCheck = true;
                response.setDeprecatedNetworkLoadMetrics(WTF::move(metrics));
            }
        }

        // https://fetch.spec.whatwg.org/#navigation-tao-check
        if (m_options.mode == FetchOptions::Mode::Navigate && !response.isRedirection())
            m_navigationTAOCheckPassed = WebCore::passesNavigationTAOCheck(m_navigationTimingAllowValuesList, SecurityOrigin::create(m_url).get());
    });

    if (m_redirectCount)
        response.setRedirected(true);

    response.setRequestIncludesCredentials(storedCredentialsPolicy() == StoredCredentialsPolicy::Use ? IncludesCredentials::Yes : IncludesCredentials::No);

    if (response.type() == ResourceResponse::Type::Opaqueredirect) {
        response.setTainting(ResourceResponse::Tainting::Opaqueredirect);
        return { };
    }

    if (m_options.mode == FetchOptions::Mode::Navigate || m_isSameOriginRequest) {
        if (m_parentOrigin && m_options.mode == FetchOptions::Mode::Navigate) {
            if (auto error = performCORPCheck(m_parentCrossOriginEmbedderPolicy, { }, *m_parentOrigin, m_url, response, ForNavigation::Yes, RefPtr { m_networkResourceLoader }.get(), originAccessPatterns()))
                return WTF::move(*error);
        }
        response.setTainting(ResourceResponse::Tainting::Basic);
        return { };
    }

    if (request.hasHTTPHeaderField(HTTPHeaderName::Range))
        response.setAsRangeRequested();

    if (m_options.mode == FetchOptions::Mode::NoCors) {
        if (auto error = performCORPCheck(m_crossOriginEmbedderPolicy, m_documentIsolationPolicy, *protect(origin()), m_url, response, ForNavigation::No, RefPtr { m_networkResourceLoader.get() }.get(), originAccessPatterns()))
            return WTF::move(*error);

        response.setTainting(ResourceResponse::Tainting::Opaque);
        return { };
    }

    ASSERT(m_options.mode == FetchOptions::Mode::Cors);

    // If we have a 304, the cached response is in WebProcess so we let WebProcess do the CORS check on the cached response.
    if (response.httpStatusCode() == httpStatus304NotModified) {
        response.setTainting(ResourceResponse::Tainting::Cors);
        return { };
    }

    auto result = passesAccessControlCheck(response, m_storedCredentialsPolicy, *protect(origin()), m_networkResourceLoader.get());
    if (!result)
        return ResourceError { String { }, 0, m_url, WTF::move(result.error()), ResourceError::Type::AccessControl };

    response.setTainting(ResourceResponse::Tainting::Cors);
    return { };
}

// https://fetch.spec.whatwg.org/#concept-tao-check
bool NetworkLoadChecker::checkTAO(const ResourceResponse& response)
{
    if (m_timingAllowFailedFlag)
        return false;

    if (m_origin) {
        const auto& timingAllowOriginString = response.httpHeaderField(HTTPHeaderName::TimingAllowOrigin);
        for (auto originWithSpace : StringView(timingAllowOriginString).split(',')) {
            auto origin = originWithSpace.trim(isASCIIWhitespaceWithoutFF<char16_t>);
            if (origin == "*"_s || (!m_hasCrossOriginRedirectTaint && origin == protect(m_origin)->toString()))
                return true;
        }
    }

    if (m_options.mode == FetchOptions::Mode::Navigate && !m_isSameOriginRequest) {
        m_timingAllowFailedFlag = true;
        return false;
    }

    m_timingAllowFailedFlag = response.tainting() != ResourceResponse::Tainting::Basic;
    return !m_timingAllowFailedFlag;
}

// https://fetch.spec.whatwg.org/#append-to-a-requests-navigation-timing-allow-values-list
void NetworkLoadChecker::appendToNavigationTimingAllowValuesList(const ResourceResponse& response)
{
    Vector<String> taoValues;
    const auto& timingAllowOriginString = response.httpHeaderField(HTTPHeaderName::TimingAllowOrigin);
    for (auto valueWithSpace : StringView(timingAllowOriginString).split(',')) {
        auto value = valueWithSpace.trim(isASCIIWhitespaceWithoutFF<char16_t>);
        if (!value.isEmpty())
            taoValues.append(value.toString());
    }
    m_navigationTimingAllowValuesList.append(WTF::move(taoValues));
}

auto NetworkLoadChecker::accessControlErrorForValidationHandler(String&& message) -> RequestOrRedirectionTripletOrError
{
    return ResourceError { String { }, 0, m_url, WTF::move(message), ResourceError::Type::AccessControl };
}

void NetworkLoadChecker::checkRequest(ResourceRequest&& request, ContentSecurityPolicyClient* client, ValidationHandler&& handler)
{
    ResourceRequest originalRequest = request;

    if (m_cspResponseHeaders && !m_cspResponseHeaders->headers().isEmpty()) {
        if (this->isRedirected()) {
            if (CheckedPtr contentSecurityPolicy = this->contentSecurityPolicy()) {
                auto type = m_options.mode == FetchOptions::Mode::Navigate ? ContentSecurityPolicy::InsecureRequestType::Navigation : ContentSecurityPolicy::InsecureRequestType::Load;
                contentSecurityPolicy->upgradeInsecureRequestIfNeeded(request, type);
            }
        }

        if (!this->isAllowedByContentSecurityPolicy(request, client)) {
            handler(this->accessControlErrorForValidationHandler("Blocked by Content Security Policy."_s));
            return;
        }
    }

#if ENABLE(CONTENT_EXTENSIONS)
    this->processContentRuleListsForLoad(WTF::move(request), [weakThis = WeakPtr { *this }, handler = WTF::move(handler), originalRequest = WTF::move(originalRequest)](auto&& result) mutable {
        if (!result.has_value()) {
            ASSERT(result.error().isCancellation());
            handler(WTF::move(result.error()));
            return;
        }

        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return handler({ ResourceError { ResourceError::Type::Cancellation }});

        if (result.value().results.shouldBlock()) {
            handler(protectedThis->accessControlErrorForValidationHandler("Blocked by content extension"_s));
            return;
        }

        if (protectedThis->shouldBlockForTrackingPolicy(result.value().request)) {
            handler(protectedThis->accessControlErrorForValidationHandler("Blocked by tracking protections"_s));
            return;
        }

        protectedThis->continueCheckingRequestOrDoSyntheticRedirect(WTF::move(originalRequest), WTF::move(result.value().request), WTF::move(handler));
    });
#else
    this->continueCheckingRequestOrDoSyntheticRedirect(WTF::move(originalRequest), WTF::move(request), WTF::move(handler));
#endif
}

#if ENABLE(CONTENT_EXTENSIONS)
static ContentExtensions::ResourceType contentExtensionResourceType(ResourceRequestRequester requester, FetchOptions::Destination destination)
{
    using ResourceType = ContentExtensions::ResourceType;

    switch (requester) {
    case ResourceRequestRequester::XHR:
    case ResourceRequestRequester::Fetch:
        return ResourceType::Fetch;
    case ResourceRequestRequester::Ping:
        return ResourceType::Ping;
    default:
        break;
    }

    switch (destination) {
    case FetchOptions::Destination::Document:
        return ResourceType::TopDocument;
    case FetchOptions::Destination::Iframe:
        return ResourceType::ChildDocument;
    case FetchOptions::Destination::Image:
        return ResourceType::Image;
    case FetchOptions::Destination::Style:
    case FetchOptions::Destination::Xslt:
        return ResourceType::StyleSheet;
    case FetchOptions::Destination::Json:
    case FetchOptions::Destination::Script:
    case FetchOptions::Destination::Text:
        return ResourceType::Script;
    case FetchOptions::Destination::Font:
        return ResourceType::Font;
    case FetchOptions::Destination::Audio:
    case FetchOptions::Destination::Track:
    case FetchOptions::Destination::Video:
        return ResourceType::Media;
    case FetchOptions::Destination::Report:
        return ResourceType::CSPReport;
    case FetchOptions::Destination::EmptyString:
    case FetchOptions::Destination::Audioworklet:
    case FetchOptions::Destination::CompressionDictionary:
    case FetchOptions::Destination::Embed:
    case FetchOptions::Destination::Environmentmap:
    case FetchOptions::Destination::Manifest:
    case FetchOptions::Destination::Model:
    case FetchOptions::Destination::Object:
    case FetchOptions::Destination::Paintworklet:
    case FetchOptions::Destination::Serviceworker:
    case FetchOptions::Destination::Sharedworker:
    case FetchOptions::Destination::Speculationrules:
    case FetchOptions::Destination::Worker:
        return ResourceType::Other;
    }

    ASSERT_NOT_REACHED();
    return ResourceType::Other;
}

bool NetworkLoadChecker::shouldBlockForTrackingPolicy(const ResourceRequest& request)
{
    if (!m_webPageProxyID)
        return false;

    RefPtr networkResourceLoader = m_networkResourceLoader.get();
    if (!networkResourceLoader)
        return false;

    auto& parameters = networkResourceLoader->parameters();
    if (parameters.isMainFrameNavigation)
        return false;

    Ref contentRuleListManager = NetworkProcess::singleton().networkContentRuleListManager();
    auto* backend = contentRuleListManager->trackingPreventionContentExtensionBackend();
    if (!backend)
        return false;

    CheckedPtr networkSession = NetworkProcess::singleton().networkSession(m_sessionID);
    if (!networkSession || !networkSession->isTrackingPreventionEnabled())
        return false;

    if (RefPtr topOrigin = parameters.topOrigin) {
        if (RegistrableDomain(request.url()).matches(topOrigin->data()))
            return false;
    }

    auto requestMethod = ContentExtensions::readRequestMethod(request.httpMethod()).value_or(ContentExtensions::RequestMethod::None);
    auto resourceType = contentExtensionResourceType(request.requester(), m_options.destination);
    if (!backend->shouldBlockLoad({ request.url(), m_mainDocumentURL, m_frameURL, resourceType, false, requestMethod }))
        return false;

    LOAD_CHECKER_RELEASE_LOG("shouldBlockForTrackingPolicy - Blocked by tracking protections");
    return true;
}
#endif // ENABLE(CONTENT_EXTENSIONS)

void NetworkLoadChecker::continueCheckingRequestOrDoSyntheticRedirect(ResourceRequest&& originalRequest, ResourceRequest&& currentRequest, ValidationHandler&& handler)
{
    // If main frame load and request has been modified, trigger a synthetic redirect.
    if (m_requestLoadType == LoadType::MainFrame && currentRequest.url() != originalRequest.url()) {
        ResourceResponse redirectResponse = ResourceResponse::syntheticRedirectResponse(originalRequest.url(), currentRequest.url());
        handler(RedirectionTriplet { WTF::move(originalRequest), WTF::move(currentRequest), WTF::move(redirectResponse) });
        return;
    }
    this->continueCheckingRequest(WTF::move(currentRequest), WTF::move(handler));
}

bool NetworkLoadChecker::isAllowedByContentSecurityPolicy(const ResourceRequest& request, WebCore::ContentSecurityPolicyClient* client)
{
    auto checkWithPolicy = [&](NOESCAPE const auto& check) -> bool {
        CheckedPtr contentSecurityPolicy = this->contentSecurityPolicy();
        if (!contentSecurityPolicy)
            return true;

        contentSecurityPolicy->setClient(client);
        auto clearContentSecurityPolicyClient = makeScopeExit([&] {
            contentSecurityPolicy->setClient(nullptr);
        });

        auto preRedirectURL = m_networkResourceLoader ? m_networkResourceLoader->originalRequest().url() : URL();
        auto redirectResponseReceived = isRedirected() ? ContentSecurityPolicy::RedirectResponseReceived::Yes : ContentSecurityPolicy::RedirectResponseReceived::No;
        return check(*contentSecurityPolicy, redirectResponseReceived, preRedirectURL);
    };

    switch (m_options.destination) {
    case FetchOptions::Destination::Audioworklet:
    case FetchOptions::Destination::Paintworklet:
        return checkWithPolicy([&](auto& contentSecurityPolicy, auto redirectResponseReceived, const auto& preRedirectURL) {
            return contentSecurityPolicy.allowScriptFromSource(request.url(), { }, redirectResponseReceived, preRedirectURL);
        });
    case FetchOptions::Destination::Worker:
    case FetchOptions::Destination::Serviceworker:
    case FetchOptions::Destination::Sharedworker:
        return checkWithPolicy([&](auto& contentSecurityPolicy, auto redirectResponseReceived, const auto& preRedirectURL) {
            return contentSecurityPolicy.allowWorkerFromSource(request.url(), { }, redirectResponseReceived, preRedirectURL);
        });
    case FetchOptions::Destination::Text:
    case FetchOptions::Destination::Json:
    case FetchOptions::Destination::Script:
    case FetchOptions::Destination::Speculationrules:
        if (request.requester() == ResourceRequestRequester::ImportScripts) {
            return checkWithPolicy([&](auto& contentSecurityPolicy, auto redirectResponseReceived, const auto& preRedirectURL) {
                return contentSecurityPolicy.allowScriptFromSource(request.url(), { }, redirectResponseReceived, preRedirectURL);
            });
        }
        // FIXME: Check CSP for non-importScripts() initiated loads.
        return true;
    case FetchOptions::Destination::CompressionDictionary:
    case FetchOptions::Destination::EmptyString:
        return checkWithPolicy([&](auto& contentSecurityPolicy, auto redirectResponseReceived, const auto& preRedirectURL) {
            return contentSecurityPolicy.allowConnectToSource(request.url(), { }, redirectResponseReceived, preRedirectURL);
        });
    case FetchOptions::Destination::Audio:
    case FetchOptions::Destination::Document:
    case FetchOptions::Destination::Embed:
    case FetchOptions::Destination::Environmentmap:
    case FetchOptions::Destination::Font:
    case FetchOptions::Destination::Image:
    case FetchOptions::Destination::Iframe:
    case FetchOptions::Destination::Manifest:
    case FetchOptions::Destination::Model:
    case FetchOptions::Destination::Object:
    case FetchOptions::Destination::Report:
    case FetchOptions::Destination::Style:
    case FetchOptions::Destination::Track:
    case FetchOptions::Destination::Video:
    case FetchOptions::Destination::Xslt:
        // FIXME: Check CSP for these destinations.
        return true;
    }
    ASSERT_NOT_REACHED();
    return true;
}

void NetworkLoadChecker::continueCheckingRequest(ResourceRequest&& request, ValidationHandler&& handler)
{
    if (m_options.credentials == FetchOptions::Credentials::SameOrigin)
        m_storedCredentialsPolicy = m_isSameOriginRequest && protect(origin())->canRequest(request.url(), originAccessPatterns()) ? StoredCredentialsPolicy::Use : StoredCredentialsPolicy::DoNotUse;

    m_isSameOriginRequest = m_isSameOriginRequest && isSameOrigin(request.url(), protect(m_origin));

    if (!crossOriginEmbedderPolicyAllowsCredentials())
        request.setAllowCookies(false);

    if (doesNotNeedCORSCheck(request.url())) {
        handler(WTF::move(request));
        return;
    }

    if (m_options.mode == FetchOptions::Mode::SameOrigin) {
        handler(accessControlErrorForValidationHandler(makeString("Unsafe attempt to load URL "_s, request.url().stringCenterEllipsizedToLength(), " from origin "_s, protect(origin())->toString(), ". Domains, protocols and ports must match.\n"_s)));
        return;
    }

    if (isRedirected()) {
        LOAD_CHECKER_RELEASE_LOG("checkRequest - Redirect requires CORS checks");
        checkCORSRedirectedRequest(WTF::move(request), WTF::move(handler));
        return;
    }

    checkCORSRequest(WTF::move(request), WTF::move(handler));
}

void NetworkLoadChecker::checkCORSRequest(ResourceRequest&& request, ValidationHandler&& handler)
{
    ASSERT(m_options.mode == FetchOptions::Mode::Cors);

    // Except in case where preflight is needed, loading should be able to continue on its own.
    switch (m_preflightPolicy) {
    case PreflightPolicy::Force:
        checkCORSRequestWithPreflight(WTF::move(request), WTF::move(handler));
        break;
    case PreflightPolicy::Consider:
        if (!m_isSimpleRequest || !isSimpleCrossOriginAccessRequest(request.httpMethod(), m_originalRequestHeaders)) {
            checkCORSRequestWithPreflight(WTF::move(request), WTF::move(handler));
            return;
        }
        [[fallthrough]];
    case PreflightPolicy::Prevent:
        updateRequestForAccessControl(request, *protect(origin()), m_storedCredentialsPolicy);
        handler(WTF::move(request));
        break;
    }
}

void NetworkLoadChecker::checkCORSRedirectedRequest(ResourceRequest&& request, ValidationHandler&& handler)
{
    ASSERT(m_options.mode == FetchOptions::Mode::Cors);
    ASSERT(isRedirected());

    // Force any subsequent request to use these checks.
    m_isSameOriginRequest = false;

    if (!protect(origin())->canRequest(m_previousURL, originAccessPatterns()) && !protocolHostAndPortAreEqual(m_previousURL, request.url())) {
        // Use an opaque origin for subsequent loads if needed.
        // https://fetch.spec.whatwg.org/#concept-http-redirect-fetch (Step 10).
        if (!m_origin || !m_origin->isOpaque())
            m_origin = SecurityOrigin::createOpaque();
    }

    // FIXME: We should set the request referrer according the referrer policy.

    // Let's fetch the request with the original headers (equivalent to request cloning specified by fetch algorithm).
    if (!request.httpHeaderFields().contains(HTTPHeaderName::Authorization))
        m_firstRequestHeaders.remove(HTTPHeaderName::Authorization);
    request.setHTTPHeaderFields(m_firstRequestHeaders);

    checkCORSRequest(WTF::move(request), WTF::move(handler));
}

void NetworkLoadChecker::checkCORSRequestWithPreflight(ResourceRequest&& request, ValidationHandler&& handler)
{
    ASSERT(m_options.mode == FetchOptions::Mode::Cors);

    m_isSimpleRequest = false;
    if (CrossOriginPreflightResultCache::singleton().canSkipPreflight(m_sessionID, { m_topOrigin->data(), m_origin->data() }, request.url(), m_storedCredentialsPolicy, request.httpMethod(), m_originalRequestHeaders)) {
        LOAD_CHECKER_RELEASE_LOG("checkCORSRequestWithPreflight - preflight can be skipped thanks to cached result");
        updateRequestForAccessControl(request, *protect(origin()), m_storedCredentialsPolicy);
        handler(WTF::move(request));
        return;
    }

    auto requestForPreflight = request;
    // We need to set header fields to m_originalRequestHeaders to correctly compute Access-Control-Request-Headers header value.
    requestForPreflight.setHTTPHeaderFields(m_originalRequestHeaders);
    NetworkCORSPreflightChecker::Parameters parameters = {
        WTF::move(requestForPreflight),
        *m_origin,
        *m_topOrigin,
        request.httpReferrer(),
        request.httpUserAgent(),
        m_sessionID,
        m_webPageProxyID,
        m_storedCredentialsPolicy,
        m_allowPrivacyProxy,
        m_advancedPrivacyProtections,
        request.hasHTTPHeaderField(HTTPHeaderName::SecFetchSite)
    };
    RefPtr networkResourceLoader = m_networkResourceLoader.get();
    m_corsPreflightChecker = NetworkCORSPreflightChecker::create(networkResourceLoader.get(), WTF::move(parameters), m_shouldCaptureExtraNetworkLoadMetrics, [weakThis = WeakPtr { *this }, request = WTF::move(request), handler = WTF::move(handler), isRedirected = isRedirected()](auto&& error) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis) {
            handler(WTF::move(request));
            return;
        }

        LOAD_CHECKER_RELEASE_LOG_WITH_THIS(protectedThis.get(), "checkCORSRequestWithPreflight - makeCrossOriginAccessRequestWithPreflight preflight complete, success=%d forRedirect=%d", error.isNull(), isRedirected);

        if (!error.isNull()) {
            handler(WTF::move(error));
            return;
        }

        if (protectedThis->m_shouldCaptureExtraNetworkLoadMetrics)
            protectedThis->m_loadInformation.transactions.append(protect(protectedThis->m_corsPreflightChecker)->takeInformation());

        auto corsPreflightChecker = std::exchange(protectedThis->m_corsPreflightChecker, nullptr);
        updateRequestForAccessControl(request, *protect(protectedThis->origin()), protectedThis->m_storedCredentialsPolicy);
        handler(WTF::move(request));
    });
    protect(m_corsPreflightChecker)->startPreflight();
}

// https://fetch.spec.whatwg.org/#cross-origin-embedder-policy-allows-credentials
// https://wicg.github.io/document-isolation-policy/#document-isolation-policy-allows-credentials
bool NetworkLoadChecker::crossOriginEmbedderPolicyAllowsCredentials() const
{
    if (m_options.mode != FetchOptions::Mode::NoCors)
        return true;
    if (m_crossOriginEmbedderPolicy.value != CrossOriginEmbedderPolicyValue::Credentialless && m_documentIsolationPolicy.value != DocumentIsolationPolicyValue::IsolateAndCredentialless)
        return true;
    return m_isSameOriginRequest;
}

StoredCredentialsPolicy NetworkLoadChecker::storedCredentialsPolicy() const
{
    return crossOriginEmbedderPolicyAllowsCredentials() ? m_storedCredentialsPolicy : StoredCredentialsPolicy::DoNotUse;
}

void NetworkLoadChecker::applyCredentialsPolicy(ResourceRequest& request, StoredCredentialsPolicy& storedCredentialsPolicy) const
{
    if (storedCredentialsPolicy == StoredCredentialsPolicy::Use)
        storedCredentialsPolicy = this->storedCredentialsPolicy();
    if (!crossOriginEmbedderPolicyAllowsCredentials())
        request.setAllowCookies(false);
}

bool NetworkLoadChecker::doesNotNeedCORSCheck(const URL& url) const
{
    if (m_options.mode == FetchOptions::Mode::NoCors || m_options.mode == FetchOptions::Mode::Navigate)
        return true;

    if (m_schemeRegistry && !m_schemeRegistry->shouldTreatURLSchemeAsCORSEnabled(url.protocol()))
        return true;

    return m_isSameOriginRequest;
}

ContentSecurityPolicy* NetworkLoadChecker::contentSecurityPolicy()
{
    if (!m_contentSecurityPolicy && m_cspResponseHeaders && !m_cspResponseHeaders->headers().isEmpty()) {
        // FIXME: Pass the URL of the protected resource instead of its origin.
        lazyInitialize(m_contentSecurityPolicy, makeUnique<ContentSecurityPolicy>(URL { protect(origin())->toRawString().releaseImpl() }, nullptr, m_networkResourceLoader.get()));
        CheckedPtr checkedContentSecurityPolicy = m_contentSecurityPolicy.get();
        checkedContentSecurityPolicy->didReceiveHeaders(*m_cspResponseHeaders, String { m_referrer }, ContentSecurityPolicy::ReportParsingErrors::No);
        if (!m_documentURL.isEmpty())
            checkedContentSecurityPolicy->setDocumentURL(m_documentURL);
    }
    return m_contentSecurityPolicy.get();
}

#if ENABLE(CONTENT_EXTENSIONS)
void NetworkLoadChecker::processContentRuleListsForLoad(ResourceRequest&& request, ContentExtensionCallback&& callback)
{
    // FIXME: Enable content blockers for navigation loads.
    if (!m_checkContentExtensions || !m_userContentControllerIdentifier || m_options.mode == FetchOptions::Mode::Navigate) {
        ContentRuleListResults results;
        callback(ContentExtensionResult { WTF::move(request), results });
        return;
    }

    protect(NetworkProcess::singleton().networkContentRuleListManager())->contentExtensionsBackend(*m_userContentControllerIdentifier, [weakThis = WeakPtr { *this }, request = WTF::move(request), callback = WTF::move(callback)](auto& backend) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis) {
            callback(makeUnexpected(ResourceError { ResourceError::Type::Cancellation }));
            return;
        }

        auto results = backend.processContentRuleListsForPingLoad(request.url(), protectedThis->m_mainDocumentURL, protectedThis->m_frameURL, request.httpMethod());
        WebCore::ContentExtensions::applyResultsToRequest(ContentRuleListResults { results }, nullptr, request);
        callback(ContentExtensionResult { WTF::move(request), results });
    });
}
#endif // ENABLE(CONTENT_EXTENSIONS)

void NetworkLoadChecker::storeRedirectionIfNeeded(const ResourceRequest& request, const ResourceResponse& response)
{
    if (!m_shouldCaptureExtraNetworkLoadMetrics)
        return;
    m_loadInformation.transactions.append(NetworkTransactionInformation { NetworkTransactionInformation::Type::Redirection, ResourceRequest { request }, ResourceResponse { response }, { } });
}

} // namespace WebKit

#undef LOAD_CHECKER_RELEASE_LOG
