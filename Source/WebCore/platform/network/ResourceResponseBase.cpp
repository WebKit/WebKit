/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2009 Google Inc. All rights reserved.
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

#include "config.h"
#include "ResourceResponseBase.h"

#include "CacheValidation.h"
#include "DataURLDecoder.h"
#include "HTTPHeaderNames.h"
#include "HTTPParsers.h"
#include "HTTPStatusCodes.h"
#include "IPAddressSpace.h"
#include "MIMEType.h"
#include "MIMETypeRegistry.h"
#include "ParsedContentRange.h"
#include "ResourceResponse.h"
#include "WebCorePersistentCoders.h"
#include <wtf/CrossThreadCopier.h>
#include <wtf/MathExtras.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/persistence/PersistentCoders.h>
#include <wtf/persistence/PersistentDecoder.h>
#include <wtf/persistence/PersistentEncoder.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringView.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ResourceResponseBase);

bool isScriptAllowedByNosniff(const ResourceResponse& response)
{
    if (!response.isNosniff())
        return true;
    return MIMETypeRegistry::isSupportedJavaScriptMIMEType(response.mimeTypeEssence());
}

ResourceResponseBase::ResourceResponseBase() = default;

ResourceResponseBase::ResourceResponseBase(URL&& url, String&& mimeType, long long expectedLength, String&& textEncodingName)
    : m_url(WTF::move(url))
    , m_mimeType(WTF::move(mimeType))
    , m_expectedContentLength(expectedLength)
    , m_textEncodingName(WTF::move(textEncodingName))
    , m_certificateInfo(CertificateInfo()) // Empty but valid for synthetic responses.
    , m_isNull(false)
{
    ASSERT(m_mimeType == extractMIMETypeFromMediaType(m_mimeType));
}

ResourceResponseBase::ResourceResponseBase(std::optional<ResourceResponseData>&& data)
    : m_url(data ? WTF::move(data->url) : URL { })
    , m_mimeType(data ? WTF::move(data->mimeType) : AtomString { })
    , m_expectedContentLength(data ? data->expectedContentLength : 0)
    , m_textEncodingName(data ? WTF::move(data->textEncodingName) : String { })
    , m_httpStatusText(data ? WTF::move(data->httpStatusText) : String { })
    , m_httpVersion(data ? WTF::move(data->httpVersion) : String { })
    , m_httpHeaderFields(data ? WTF::move(data->httpHeaderFields) : HTTPHeaderMap { })
    , m_networkLoadMetrics(data && data->networkLoadMetrics ? Box<NetworkLoadMetrics>::create(WTF::move(*data->networkLoadMetrics)) : Box<NetworkLoadMetrics> { })
    , m_certificateInfo(data ? WTF::move(data->certificateInfo) : std::nullopt)
    , m_httpStatusCode(data ? data->httpStatusCode : 0)
    , m_isNull(!data)
    , m_usedLegacyTLS(data ? data->usedLegacyTLS : UsedLegacyTLS::No)
    , m_wasPrivateRelayed(data ? data->wasPrivateRelayed : WasPrivateRelayed::No)
    , m_proxyName(data ? WTF::move(data->proxyName) : String { })
    , m_resolvedCNAMEChain(data ? WTF::move(data->resolvedCNAMEChain) : Vector<String> { })
    , m_isRedirected(data ? data->isRedirected : false)
    , m_isRangeRequested(data ? data->isRangeRequested : false)
    , m_requestIncludesCredentials(data ? data->requestIncludesCredentials : IncludesCredentials::Yes)
    , m_tainting(data ? data->tainting : Tainting::Basic)
    , m_source(data ? data->source : Source::Unknown)
    , m_type(data ? data->type : Type::Default)
    , m_ipAddressSpace(data ? data->ipAddressSpace : IPAddressSpace::Unknown)
{
    ASSERT(m_mimeType == extractMIMETypeFromMediaType(m_mimeType));
}

ResourceResponseData ResourceResponseData::isolatedCopy() const
{
    ResourceResponseData result;
    result.url = url;
    result.mimeType = mimeType;
    result.expectedContentLength = expectedContentLength;
    result.textEncodingName = textEncodingName;
    result.httpStatusCode = httpStatusCode;
    result.httpStatusText = httpStatusText;
    result.httpVersion = httpVersion;
    result.httpHeaderFields = httpHeaderFields;
    if (networkLoadMetrics)
        result.networkLoadMetrics = networkLoadMetrics->isolatedCopy();
    result.source = source;
    result.type = type;
    result.tainting = tainting;
    result.isRedirected = isRedirected;
    result.usedLegacyTLS = usedLegacyTLS;
    result.wasPrivateRelayed = wasPrivateRelayed;
    result.proxyName = proxyName;
    result.isRangeRequested = isRangeRequested;
    result.certificateInfo = certificateInfo;
    result.ipAddressSpace = ipAddressSpace;
    result.requestIncludesCredentials = requestIncludesCredentials;
    result.resolvedCNAMEChain = resolvedCNAMEChain;
    return result;
}

ResourceResponseData ResourceResponseBase::crossThreadData() const
{
    CrossThreadData data;
    data.url = url();
    data.mimeType = mimeType();
    data.expectedContentLength = expectedContentLength();
    data.textEncodingName = textEncodingName();
    data.httpStatusCode = httpStatusCode();
    data.httpStatusText = httpStatusText();
    data.httpVersion = httpVersion();

    data.httpHeaderFields = httpHeaderFields();
    if (m_networkLoadMetrics)
        data.networkLoadMetrics = m_networkLoadMetrics->isolatedCopy();
    data.source = m_source;
    data.type = m_type;
    data.tainting = m_tainting;
    data.isRedirected = m_isRedirected;
    data.usedLegacyTLS = m_usedLegacyTLS;
    data.wasPrivateRelayed = m_wasPrivateRelayed;
    data.proxyName = m_proxyName;
    data.isRangeRequested = m_isRangeRequested;
    data.certificateInfo = m_certificateInfo;
    data.ipAddressSpace = m_ipAddressSpace;
    data.requestIncludesCredentials = m_requestIncludesCredentials;
    data.resolvedCNAMEChain = m_resolvedCNAMEChain;

    return data;
}

ResourceResponse ResourceResponseBase::fromCrossThreadData(CrossThreadData&& data)
{
    ResourceResponse response;

    response.setURL(WTF::move(data.url));
    response.setMimeType(WTF::move(data.mimeType));
    response.setExpectedContentLength(data.expectedContentLength);
    response.setTextEncodingName(WTF::move(data.textEncodingName));

    response.setHTTPStatusCode(data.httpStatusCode);
    response.setHTTPStatusText(WTF::move(data.httpStatusText));
    response.setHTTPVersion(WTF::move(data.httpVersion));

    response.m_httpHeaderFields = WTF::move(data.httpHeaderFields);
    if (data.networkLoadMetrics)
        response.m_networkLoadMetrics = Box<NetworkLoadMetrics>::create(WTF::move(data.networkLoadMetrics.value()));
    else
        response.m_networkLoadMetrics = nullptr;
    response.m_source = data.source;
    response.m_type = data.type;
    response.m_tainting = data.tainting;
    response.m_isRedirected = data.isRedirected;
    response.m_usedLegacyTLS =  data.usedLegacyTLS;
    response.m_wasPrivateRelayed = data.wasPrivateRelayed;
    response.m_proxyName = WTF::move(data.proxyName);
    response.m_isRangeRequested = data.isRangeRequested;
    response.m_certificateInfo = WTF::move(data.certificateInfo);
    response.m_ipAddressSpace = data.ipAddressSpace;
    response.m_requestIncludesCredentials = data.requestIncludesCredentials;
    response.m_resolvedCNAMEChain = WTF::move(data.resolvedCNAMEChain);
    return response;
}

ResourceResponse ResourceResponseBase::syntheticRedirectResponse(const URL& fromURL, const URL& toURL)
{
    ResourceResponse redirectResponse;
    redirectResponse.setURL(URL { fromURL });
    redirectResponse.setHTTPStatusCode(302);
    redirectResponse.setHTTPVersion("HTTP/1.1"_s);
    redirectResponse.setHTTPHeaderField(HTTPHeaderName::Location, toURL.string());
    redirectResponse.setHTTPHeaderField(HTTPHeaderName::CacheControl, "no-store"_s);

    return redirectResponse;
}

ResourceResponse ResourceResponseBase::dataURLResponse(const URL& url, const DataURLDecoder::Result& result)
{
    ResourceResponse dataResponse { URL { url }, String { result.mimeType }, static_cast<long long>(result.data.size()), String { result.charset } };
    dataResponse.setHTTPStatusCode(200);
    dataResponse.setHTTPStatusText("OK"_s);
    dataResponse.setHTTPHeaderField(HTTPHeaderName::ContentType, result.contentType);
    dataResponse.setSource(ResourceResponse::Source::Network);

    return dataResponse;
}

ResourceResponse ResourceResponseBase::responseForMIMEType(URL&& url, const String& mimeType, long long expectedLength, const String& textEncodingName)
{
    String encoding = textEncodingName.isEmpty() ? extractCharsetFromMediaType(mimeType).toString() : textEncodingName;
    return ResourceResponse { WTF::move(url), extractMIMETypeFromMediaType(mimeType), expectedLength, WTF::move(encoding) };
}

ResourceResponse ResourceResponseBase::filter(const ResourceResponse& response, PerformExposeAllHeadersCheck performCheck)
{
    if (response.tainting() == Tainting::Opaque) {
        ResourceResponse opaqueResponse;
        opaqueResponse.setTainting(Tainting::Opaque);
        opaqueResponse.setType(Type::Opaque);
        return opaqueResponse;
    }

    if (response.tainting() == Tainting::Opaqueredirect) {
        ResourceResponse opaqueResponse;
        opaqueResponse.setTainting(Tainting::Opaqueredirect);
        opaqueResponse.setType(Type::Opaqueredirect);
        opaqueResponse.setURL(URL { response.url() });
        return opaqueResponse;
    }

    ResourceResponse filteredResponse = response;
    // Let's initialize filteredResponse to remove some header fields.
    filteredResponse.lazyInit(AllFields);

    filteredResponse.m_httpHeaderFields.remove(HTTPHeaderName::SetCookie);
    filteredResponse.m_httpHeaderFields.remove(HTTPHeaderName::SetCookie2);

    if (response.tainting() == Tainting::Basic) {
        filteredResponse.setType(Type::Basic);
        return filteredResponse;
    }

    ASSERT(response.tainting() == Tainting::Cors);
    filteredResponse.setType(Type::Cors);

    auto accessControlExposeHeaderSet = valueOrDefault(parseAccessControlAllowList<ASCIICaseInsensitiveHash>(response.httpHeaderField(HTTPHeaderName::AccessControlExposeHeaders)));
    if (performCheck == PerformExposeAllHeadersCheck::Yes && accessControlExposeHeaderSet.contains<HashTranslatorASCIILiteral>("*"_s))
        return filteredResponse;

    filteredResponse.m_httpHeaderFields.uncommonHeaders().removeAllMatching([&](auto& entry) {
        return !isCrossOriginSafeHeader(entry.key, accessControlExposeHeaderSet);
    });
    filteredResponse.m_httpHeaderFields.commonHeaders().removeAllMatching([&](auto& entry) {
        return !isCrossOriginSafeHeader(entry.key, accessControlExposeHeaderSet);
    });

    return filteredResponse;
}

bool ResourceResponseBase::isInHTTPFamily() const
{
    lazyInit(CommonFieldsOnly);

    return m_url.protocolIsInHTTPFamily();
}

const URL& ResourceResponseBase::url() const
{
    lazyInit(CommonFieldsOnly);

    return m_url;
}

void ResourceResponseBase::setURL(URL&& url)
{
    lazyInit(CommonFieldsOnly);
    m_isNull = false;

    m_url = WTF::move(url);

    // FIXME: Should invalidate or update platform response if present.
}

const String& ResourceResponseBase::mimeType() const
{
    lazyInit(CommonFieldsOnly);

    return m_mimeType; 
}

void ResourceResponseBase::setMimeType(String&& mimeType)
{
    lazyInit(CommonFieldsOnly);
    m_isNull = false;

    // FIXME: MIME type is determined by HTTP Content-Type header. We should update the header, so that it doesn't disagree with m_mimeType.
    ASSERT(mimeType == extractMIMETypeFromMediaType(mimeType));
    m_mimeType = WTF::move(mimeType);

    // FIXME: Should invalidate or update platform response if present.
}

const String& ResourceResponseBase::mimeTypeEssence() const
{
    lazyInit(CommonFieldsOnly);
    if (!m_haveParsedContentTypeHeader)
        parseContentTypeHeader();
    return m_mimeTypeEssence;
}

std::optional<MIMEType> ResourceResponseBase::parseContentTypeHeader() const
{
    auto mimeType = extractMIMEType(m_httpHeaderFields);
    m_mimeTypeEssence = mimeType ? mimeType->essence() : nullString();
    m_haveParsedContentTypeHeader = true;
    return mimeType;
}

void ResourceResponseBase::setTextEncodingNameFromContentTypeHeader()
{
    auto mimeType = parseContentTypeHeader();
    m_textEncodingName = mimeType ? mimeType->charset() : nullString();
}

long long ResourceResponseBase::expectedContentLength() const 
{
    lazyInit(CommonFieldsOnly);

    return m_expectedContentLength;
}

void ResourceResponseBase::setExpectedContentLength(long long expectedContentLength)
{
    lazyInit(CommonFieldsOnly);
    m_isNull = false;

    // FIXME: Content length is determined by HTTP Content-Length header. We should update the header, so that it doesn't disagree with m_expectedContentLength.
    m_expectedContentLength = expectedContentLength; 

    // FIXME: Should invalidate or update platform response if present.
}

const String& ResourceResponseBase::textEncodingName() const
{
    lazyInit(CommonFieldsOnly);

    return m_textEncodingName;
}

void ResourceResponseBase::setTextEncodingName(String&& encodingName)
{
    lazyInit(CommonFieldsOnly);
    m_isNull = false;

    // FIXME: Text encoding is determined by HTTP Content-Type header. We should update the header, so that it doesn't disagree with m_textEncodingName.
    m_textEncodingName = WTF::move(encodingName);

    // FIXME: Should invalidate or update platform response if present.
}

void ResourceResponseBase::setType(Type type)
{
    m_isNull = false;
    m_type = type;
}

void ResourceResponseBase::includeCertificateInfo(std::span<const std::byte> auditToken) const
{
    if (m_certificateInfo)
        return;
    m_certificateInfo = downcast<ResourceResponse>(*this).platformCertificateInfo(auditToken);
}

String ResourceResponseBase::suggestedFilename() const
{
    return downcast<ResourceResponse>(*this).platformSuggestedFilename();
}

String ResourceResponseBase::sanitizeSuggestedFilename(const String& suggestedFilename)
{
    if (suggestedFilename.isEmpty())
        return suggestedFilename;

    ResourceResponse response { { { }, "http://example.com/"_s }, { }, -1, { } };
    response.setHTTPStatusCode(200);
    String escapedSuggestedFilename = makeStringByReplacingAll(suggestedFilename, '\\', "\\\\"_s);
    escapedSuggestedFilename = makeStringByReplacingAll(escapedSuggestedFilename, '"', "\\\""_s);
    response.setHTTPHeaderField(HTTPHeaderName::ContentDisposition, makeString("attachment; filename=\""_s, escapedSuggestedFilename, '"'));
    return response.suggestedFilename();
}

bool ResourceResponseBase::isNosniff() const
{
    return parseContentTypeOptionsHeader(httpHeaderField(HTTPHeaderName::XContentTypeOptions)) == ContentTypeOptionsDisposition::Nosniff;
}

bool ResourceResponseBase::isSuccessful() const
{
    return isHttpOkStatus(httpStatusCode());
}

int ResourceResponseBase::httpStatusCode() const
{
    lazyInit(CommonFieldsOnly);

    return m_httpStatusCode;
}

void ResourceResponseBase::setHTTPStatusCode(int statusCode)
{
    lazyInit(CommonFieldsOnly);

    m_httpStatusCode = statusCode;
    m_isNull = false;

    // FIXME: Should invalidate or update platform response if present.
}

bool ResourceResponseBase::isRedirection() const
{
    return isHttpRedirectStatus(m_httpStatusCode);
}

const String& ResourceResponseBase::httpStatusText() const
{
    lazyInit(AllFields);

    return m_httpStatusText; 
}

void ResourceResponseBase::setHTTPStatusText(String&& statusText)
{
    lazyInit(AllFields);

    m_httpStatusText = WTF::move(statusText);

    // FIXME: Should invalidate or update platform response if present.
}

const String& ResourceResponseBase::httpVersion() const
{
    lazyInit(AllFields);
    
    return m_httpVersion;
}

void ResourceResponseBase::setHTTPVersion(String&& versionText)
{
    lazyInit(AllFields);
    
    m_httpVersion = WTF::move(versionText);
    
    // FIXME: Should invalidate or update platform response if present.
}

NODELETE static bool isSafeRedirectionResponseHeader(HTTPHeaderName name)
{
    // WebCore needs to keep location and cache related headers as it does caching.
    // We also keep CORS/ReferrerPolicy headers until CORS checks/Referrer computation are done in NetworkProcess.
    return name == HTTPHeaderName::Location
        || name == HTTPHeaderName::ReferrerPolicy
        || name == HTTPHeaderName::CacheControl
        || name == HTTPHeaderName::Date
        || name == HTTPHeaderName::Expires
        || name == HTTPHeaderName::ETag
        || name == HTTPHeaderName::LastModified
        || name == HTTPHeaderName::Age
        || name == HTTPHeaderName::Pragma
        || name == HTTPHeaderName::Refresh
        || name == HTTPHeaderName::Vary
        || name == HTTPHeaderName::CrossOriginOpenerPolicy
        || name == HTTPHeaderName::CrossOriginOpenerPolicyReportOnly
        || name == HTTPHeaderName::CrossOriginEmbedderPolicy
        || name == HTTPHeaderName::CrossOriginEmbedderPolicyReportOnly
        || name == HTTPHeaderName::AccessControlAllowCredentials
        || name == HTTPHeaderName::AccessControlAllowHeaders
        || name == HTTPHeaderName::AccessControlAllowMethods
        || name == HTTPHeaderName::AccessControlAllowOrigin
        || name == HTTPHeaderName::AccessControlExposeHeaders
        || name == HTTPHeaderName::AccessControlMaxAge
        || name == HTTPHeaderName::CrossOriginResourcePolicy
        || name == HTTPHeaderName::TimingAllowOrigin;
}

NODELETE static bool isSafeCrossOriginResponseHeader(HTTPHeaderName name)
{
    // All known response headers used in WebProcesses.
    return name == HTTPHeaderName::AcceptRanges
        || name == HTTPHeaderName::AccessControlAllowCredentials
        || name == HTTPHeaderName::AccessControlAllowHeaders
        || name == HTTPHeaderName::AccessControlAllowMethods
        || name == HTTPHeaderName::AccessControlAllowOrigin
        || name == HTTPHeaderName::AccessControlExposeHeaders
        || name == HTTPHeaderName::AccessControlMaxAge
        || name == HTTPHeaderName::AccessControlRequestHeaders
        || name == HTTPHeaderName::AccessControlRequestMethod
        || name == HTTPHeaderName::Age
        || name == HTTPHeaderName::CacheControl
        || name == HTTPHeaderName::ContentDisposition
        || name == HTTPHeaderName::ContentEncoding
        || name == HTTPHeaderName::ContentLanguage
        || name == HTTPHeaderName::ContentLength
        || name == HTTPHeaderName::ContentRange
        || name == HTTPHeaderName::ContentSecurityPolicy
        || name == HTTPHeaderName::ContentSecurityPolicyReportOnly
        || name == HTTPHeaderName::ContentType
        || name == HTTPHeaderName::CrossOriginResourcePolicy
        || name == HTTPHeaderName::Date
        || name == HTTPHeaderName::ETag
        || name == HTTPHeaderName::Expires
        || name == HTTPHeaderName::IcyMetaInt
        || name == HTTPHeaderName::IcyMetadata
        || name == HTTPHeaderName::LastEventID
        || name == HTTPHeaderName::LastModified
        || name == HTTPHeaderName::Link
        || name == HTTPHeaderName::Location
        || name == HTTPHeaderName::Pragma
        || name == HTTPHeaderName::Range
        || name == HTTPHeaderName::ReferrerPolicy
        || name == HTTPHeaderName::Refresh
        || name == HTTPHeaderName::ServerTiming
        || name == HTTPHeaderName::SourceMap
        || name == HTTPHeaderName::XSourceMap
        || name == HTTPHeaderName::TimingAllowOrigin
        || name == HTTPHeaderName::Trailer
        || name == HTTPHeaderName::Vary
        || name == HTTPHeaderName::XContentTypeOptions
        || name == HTTPHeaderName::XFrameOptions
        || name == HTTPHeaderName::XXSSProtection;
}

void ResourceResponseBase::sanitizeHTTPHeaderFieldsAccordingToTainting()
{
    switch (m_tainting) {
    case ResourceResponse::Tainting::Basic:
        break;
    case ResourceResponse::Tainting::Cors: {
        auto corsSafeHeaderSet = valueOrDefault(parseAccessControlAllowList<ASCIICaseInsensitiveHash>(httpHeaderField(HTTPHeaderName::AccessControlExposeHeaders)));
        if (corsSafeHeaderSet.contains<HashTranslatorASCIILiteral>("*"_s))
            return;

        m_httpHeaderFields.commonHeaders().removeAllMatching([&corsSafeHeaderSet](auto& header) {
            return !isSafeCrossOriginResponseHeader(header.key) && !corsSafeHeaderSet.contains<HashTranslatorASCIILiteralCaseInsensitive>(httpHeaderNameString(header.key));
        });
        m_httpHeaderFields.uncommonHeaders().removeAllMatching([&corsSafeHeaderSet](auto& header) { return !corsSafeHeaderSet.contains(header.key); });
        break;
    }
    case ResourceResponse::Tainting::Opaque:
    case ResourceResponse::Tainting::Opaqueredirect:
        m_httpHeaderFields.commonHeaders().removeAllMatching([](auto& header) { return !isSafeCrossOriginResponseHeader(header.key); });
        m_httpHeaderFields.uncommonHeaders().clear();
        break;
    }
}

void ResourceResponseBase::sanitizeHTTPHeaderFields(SanitizationType type)
{
    lazyInit(AllFields);

    m_httpHeaderFields.remove(HTTPHeaderName::SetCookie);
    m_httpHeaderFields.remove(HTTPHeaderName::SetCookie2);

    switch (type) {
    case SanitizationType::RemoveCookies:
        return;
    case SanitizationType::Redirection: {
        m_httpHeaderFields.commonHeaders().removeAllMatching([](auto& header) { return !isSafeRedirectionResponseHeader(header.key); });
        m_httpHeaderFields.uncommonHeaders().clear();
        m_haveParsedContentTypeHeader = false;
        return;
    }
    case SanitizationType::CrossOriginSafe:
        sanitizeHTTPHeaderFieldsAccordingToTainting();
    }
}

bool ResourceResponseBase::isHTTP09() const
{
    lazyInit(AllFields);

    return m_httpVersion.startsWith("HTTP/0.9"_s);
}

String ResourceResponseBase::httpHeaderField(StringView name) const
{
    lazyInit(CommonFieldsOnly);

    // If we already have the header, just return it instead of consuming memory by grabing all headers.
    String value = m_httpHeaderFields.get(name);
    if (!value.isEmpty())        
        return value;

    lazyInit(AllFields);

    return m_httpHeaderFields.get(name); 
}

String ResourceResponseBase::httpHeaderField(HTTPHeaderName name) const
{
    lazyInit(CommonFieldsOnly);

    // If we already have the header, just return it instead of consuming memory by grabing all headers.
    String value = m_httpHeaderFields.get(name);
    if (!value.isEmpty())
        return value;

    lazyInit(AllFields);

    return m_httpHeaderFields.get(name); 
}

void ResourceResponseBase::updateHeaderParsedState(HTTPHeaderName name)
{
    switch (name) {
    case HTTPHeaderName::Age:
        m_haveParsedAgeHeader = false;
        break;

    case HTTPHeaderName::CacheControl:
    case HTTPHeaderName::Pragma:
        m_haveParsedCacheControlHeader = false;
        break;

    case HTTPHeaderName::Date:
        m_haveParsedDateHeader = false;
        break;

    case HTTPHeaderName::Expires:
        m_haveParsedExpiresHeader = false;
        break;

    case HTTPHeaderName::LastModified:
        m_haveParsedLastModifiedHeader = false;
        break;

    case HTTPHeaderName::ContentRange:
        m_haveParsedContentRangeHeader = false;
        break;

    case HTTPHeaderName::ContentType:
        m_haveParsedContentTypeHeader = false;
        break;

    default:
        break;
    }
}

void ResourceResponseBase::setHTTPHeaderField(const String& name, const String& value)
{
    HTTPHeaderName headerName;
    if (findHTTPHeaderName(name, headerName))
        setHTTPHeaderField(headerName, value);
    else
        setUncommonHTTPHeaderField(name, value);
}

void ResourceResponseBase::setUncommonHTTPHeaderField(const String& name, const String& value)
{
    lazyInit(AllFields);

    m_httpHeaderFields.setUncommonHeader(name, value);

    // FIXME: Should invalidate or update platform response if present.
}

void ResourceResponseBase::setHTTPHeaderFields(HTTPHeaderMap&& headerFields)
{
    lazyInit(AllFields);

    m_httpHeaderFields = WTF::move(headerFields);
    m_haveParsedContentTypeHeader = false;
}

void ResourceResponseBase::setHTTPHeaderField(HTTPHeaderName name, const String& value)
{
    lazyInit(AllFields);

    updateHeaderParsedState(name);

    m_httpHeaderFields.set(name, value);

    // FIXME: Should invalidate or update platform response if present.
}

void ResourceResponseBase::addHTTPHeaderField(HTTPHeaderName name, const String& value)
{
    lazyInit(AllFields);
    updateHeaderParsedState(name);
    m_httpHeaderFields.add(name, value);
}

void ResourceResponseBase::addHTTPHeaderField(const String& name, const String& value)
{
    HTTPHeaderName headerName;
    if (findHTTPHeaderName(name, headerName))
        addHTTPHeaderField(headerName, value);
    else
        addUncommonHTTPHeaderField(name, value);
}

void ResourceResponseBase::addUncommonHTTPHeaderField(const String& name, const String& value)
{
    lazyInit(AllFields);
    m_httpHeaderFields.addUncommonHeader(name, value);
}

void ResourceResponseBase::removeHTTPHeaderField(HTTPHeaderName name)
{
    lazyInit(AllFields);
    updateHeaderParsedState(name);
    m_httpHeaderFields.remove(name);
}

const HTTPHeaderMap& ResourceResponseBase::httpHeaderFields() const
{
    lazyInit(AllFields);

    return m_httpHeaderFields;
}

void ResourceResponseBase::parseCacheControlDirectives() const
{
    ASSERT(!m_haveParsedCacheControlHeader);

    lazyInit(CommonFieldsOnly);

    m_cacheControlDirectives = WebCore::parseCacheControlDirectives(m_httpHeaderFields);
    m_haveParsedCacheControlHeader = true;
}
    
bool ResourceResponseBase::cacheControlContainsNoCache() const
{
    if (!m_haveParsedCacheControlHeader)
        parseCacheControlDirectives();
    return m_cacheControlDirectives.noCache;
}

bool ResourceResponseBase::cacheControlContainsNoStore() const
{
    if (!m_haveParsedCacheControlHeader)
        parseCacheControlDirectives();
    return m_cacheControlDirectives.noStore;
}

bool ResourceResponseBase::cacheControlContainsPublic() const
{
    if (!m_haveParsedCacheControlHeader)
        parseCacheControlDirectives();
    return m_cacheControlDirectives.isPublic;
}

bool ResourceResponseBase::cacheControlContainsMustRevalidate() const
{
    if (!m_haveParsedCacheControlHeader)
        parseCacheControlDirectives();
    return m_cacheControlDirectives.mustRevalidate;
}
    
bool ResourceResponseBase::cacheControlContainsImmutable() const
{
    if (!m_haveParsedCacheControlHeader)
        parseCacheControlDirectives();
    return m_cacheControlDirectives.immutable;
}

bool ResourceResponseBase::hasCacheValidatorFields() const
{
    lazyInit(CommonFieldsOnly);

    return !m_httpHeaderFields.get(HTTPHeaderName::LastModified).isEmpty() || !m_httpHeaderFields.get(HTTPHeaderName::ETag).isEmpty();
}

std::optional<Seconds> ResourceResponseBase::cacheControlMaxAge() const
{
    if (!m_haveParsedCacheControlHeader)
        parseCacheControlDirectives();
    return m_cacheControlDirectives.maxAge;
}

std::optional<Seconds> ResourceResponseBase::cacheControlStaleWhileRevalidate() const
{
    if (!m_haveParsedCacheControlHeader)
        parseCacheControlDirectives();
    return m_cacheControlDirectives.staleWhileRevalidate;
}

static std::optional<WallTime> parseDateValueInHeader(const HTTPHeaderMap& headers, HTTPHeaderName headerName)
{
    String headerValue = headers.get(headerName);
    if (headerValue.isEmpty())
        return std::nullopt;
    // This handles all date formats required by RFC2616:
    // Sun, 06 Nov 1994 08:49:37 GMT  ; RFC 822, updated by RFC 1123
    // Sunday, 06-Nov-94 08:49:37 GMT ; RFC 850, obsoleted by RFC 1036
    // Sun Nov  6 08:49:37 1994       ; ANSI C's asctime() format
    return parseHTTPDate(headerValue);
}

std::optional<WallTime> ResourceResponseBase::date() const
{
    lazyInit(CommonFieldsOnly);

    if (!m_haveParsedDateHeader) {
        m_date = parseDateValueInHeader(m_httpHeaderFields, HTTPHeaderName::Date);
        m_haveParsedDateHeader = true;
    }
    return m_date;
}

std::optional<Seconds> ResourceResponseBase::age() const
{
    lazyInit(CommonFieldsOnly);

    if (!m_haveParsedAgeHeader) {
        String headerValue = m_httpHeaderFields.get(HTTPHeaderName::Age);
        bool ok;
        double ageDouble = headerValue.toDouble(&ok);
        if (ok)
            m_age = Seconds { ageDouble };
        m_haveParsedAgeHeader = true;
    }
    return m_age;
}

std::optional<WallTime> ResourceResponseBase::expires() const
{
    lazyInit(CommonFieldsOnly);

    if (!m_haveParsedExpiresHeader) {
        m_expires = parseDateValueInHeader(m_httpHeaderFields, HTTPHeaderName::Expires);
        m_haveParsedExpiresHeader = true;
    }
    return m_expires;
}

std::optional<WallTime> ResourceResponseBase::lastModified() const
{
    lazyInit(CommonFieldsOnly);

    if (!m_haveParsedLastModifiedHeader) {
        m_lastModified = parseDateValueInHeader(m_httpHeaderFields, HTTPHeaderName::LastModified);
#if PLATFORM(COCOA)
        // CFNetwork converts malformed dates into Epoch so we need to treat Epoch as
        // an invalid value (rdar://problem/22352838).
        const WallTime epoch = WallTime::fromRawSeconds(0);
        if (m_lastModified && m_lastModified.value() == epoch)
            m_lastModified = std::nullopt;
#endif
        m_haveParsedLastModifiedHeader = true;
    }
    return m_lastModified;
}

static ParsedContentRange parseContentRangeInHeader(const HTTPHeaderMap& headers)
{
    String contentRangeValue = headers.get(HTTPHeaderName::ContentRange);
    if (contentRangeValue.isEmpty())
        return ParsedContentRange();

    return ParsedContentRange(contentRangeValue);
}

const ParsedContentRange& ResourceResponseBase::contentRange() const
{
    lazyInit(CommonFieldsOnly);

    if (!m_haveParsedContentRangeHeader) {
        m_contentRange = parseContentRangeInHeader(m_httpHeaderFields);
        m_haveParsedContentRangeHeader = true;
    }

    return m_contentRange;
}

bool ResourceResponseBase::isAttachment() const
{
    lazyInit(AllFields);

    auto value = m_httpHeaderFields.get(HTTPHeaderName::ContentDisposition);
    return equalLettersIgnoringASCIICase(StringView(value).left(value.find(';')).trim(isUnicodeCompatibleASCIIWhitespace<char16_t>), "attachment"_s);
}

bool ResourceResponseBase::isAttachmentWithFilename() const
{
    lazyInit(AllFields);

    String contentDisposition = m_httpHeaderFields.get(HTTPHeaderName::ContentDisposition);
    if (contentDisposition.isNull())
        return false;

    StringView contentDispositionView { contentDisposition };
    if (!equalLettersIgnoringASCIICase(contentDispositionView.left(contentDispositionView.find(';')).trim(isUnicodeCompatibleASCIIWhitespace<char16_t>), "attachment"_s))
        return false;

    return !filenameFromHTTPContentDisposition(contentDispositionView).isNull();
}

ResourceResponseBase::Source ResourceResponseBase::source() const
{
    lazyInit(AllFields);

    return m_source;
}

void ResourceResponseBase::lazyInit(InitLevel initLevel) const
{
    const_cast<ResourceResponse&>(downcast<ResourceResponse>(*this)).platformLazyInit(initLevel);
}

bool ResourceResponseBase::equalForWebKitLegacyChallengeComparison(const ResourceResponse& a, const ResourceResponse& b)
{
    if (a.isNull() != b.isNull())
        return false;  
    if (a.url() != b.url())
        return false;
    if (a.mimeType() != b.mimeType())
        return false;
    if (a.expectedContentLength() != b.expectedContentLength())
        return false;
    if (a.textEncodingName() != b.textEncodingName())
        return false;
    if (a.suggestedFilename() != b.suggestedFilename())
        return false;
    if (a.httpStatusCode() != b.httpStatusCode())
        return false;
    if (a.httpStatusText() != b.httpStatusText())
        return false;
    if (a.httpHeaderFields() != b.httpHeaderFields())
        return false;
    return ResourceResponse::platformCompare(a, b);
}

bool ResourceResponseBase::containsInvalidHTTPHeaders() const
{
    for (auto& header : httpHeaderFields()) {
        if (!isValidHTTPHeaderValue(header.value.trim(isASCIIWhitespaceWithoutFF<char16_t>)))
            return true;
    }
    return false;
}

std::optional<ResourceResponseData> ResourceResponseBase::getResponseData() const
{
    if (m_isNull)
        return std::nullopt;
    lazyInit(AllFields);
    
    return { ResourceResponseData {
        URL { m_url },
        String { m_mimeType },
        m_expectedContentLength,
        String { m_textEncodingName },
        m_httpStatusCode,
        String { m_httpStatusText },
        String { m_httpVersion },
        HTTPHeaderMap { m_httpHeaderFields },
        m_networkLoadMetrics ? std::optional(*m_networkLoadMetrics) : std::nullopt,
        m_source,
        m_type,
        m_tainting,
        m_isRedirected,
        m_usedLegacyTLS,
        m_wasPrivateRelayed,
        String { m_proxyName },
        m_isRangeRequested,
        std::optional<CertificateInfo> { m_certificateInfo },
        m_ipAddressSpace,
        m_requestIncludesCredentials,
        Vector<String> { m_resolvedCNAMEChain }
    } };
}

} // namespace WebCore

namespace WTF::Persistence {

enum class PersistedResponseFlag : uint32_t {
    // Removing or reinterpreting bits requires a version bump
    IsRedirected = 1 << 0,
    UsedLegacyTLS = 1 << 1,
    WasPrivateRelayed = 1 << 2,
    IsRangeRequested = 1 << 3,
    RequestIncludesCredentials = 1 << 4,
    // Bits 5+ are for future fields: a present bit and a value bit
};

void Coder<WebCore::ResourceResponseData>::encodeForPersistence(Encoder& encoder, const WebCore::ResourceResponseData& data)
{
    // Changing this encoding, other than claiming a new flag bit, requires bumping currentVersion in CacheStorageDiskStore.cpp, or existing records become unreadable.
    OptionSet<PersistedResponseFlag> flags;
    flags.set(PersistedResponseFlag::IsRedirected, data.isRedirected);
    flags.set(PersistedResponseFlag::UsedLegacyTLS, data.usedLegacyTLS == WebCore::UsedLegacyTLS::Yes);
    flags.set(PersistedResponseFlag::WasPrivateRelayed, data.wasPrivateRelayed == WebCore::WasPrivateRelayed::Yes);
    flags.set(PersistedResponseFlag::IsRangeRequested, data.isRangeRequested);
    flags.set(PersistedResponseFlag::RequestIncludesCredentials, data.requestIncludesCredentials == WebCore::IncludesCredentials::Yes);

    encoder << data.url;
    encoder << data.mimeType;
    encoder << static_cast<int64_t>(data.expectedContentLength);
    encoder << data.textEncodingName;
    encoder << data.httpStatusText;
    encoder << data.httpVersion;
    encoder << data.httpHeaderFields;
    encoder << data.httpStatusCode;
    encoder << data.certificateInfo;
    encoder << data.source;
    encoder << data.type;
    encoder << data.tainting;
    encoder << data.proxyName;
    encoder << data.ipAddressSpace;
    encoder << flags.toRaw();
}

std::optional<WebCore::ResourceResponseData> Coder<WebCore::ResourceResponseData>::decodeForPersistence(Decoder& decoder)
{
    std::optional<URL> url;
    decoder >> url;
    if (!url)
        return std::nullopt;

    std::optional<String> mimeType;
    decoder >> mimeType;
    if (!mimeType)
        return std::nullopt;

    std::optional<int64_t> expectedContentLength;
    decoder >> expectedContentLength;
    if (!expectedContentLength)
        return std::nullopt;

    std::optional<String> textEncodingName;
    decoder >> textEncodingName;
    if (!textEncodingName)
        return std::nullopt;

    std::optional<String> httpStatusText;
    decoder >> httpStatusText;
    if (!httpStatusText)
        return std::nullopt;

    std::optional<String> httpVersion;
    decoder >> httpVersion;
    if (!httpVersion)
        return std::nullopt;

    std::optional<WebCore::HTTPHeaderMap> httpHeaderFields;
    decoder >> httpHeaderFields;
    if (!httpHeaderFields)
        return std::nullopt;

    std::optional<short> httpStatusCode;
    decoder >> httpStatusCode;
    if (!httpStatusCode)
        return std::nullopt;

    std::optional<std::optional<WebCore::CertificateInfo>> certificateInfo;
    decoder >> certificateInfo;
    if (!certificateInfo)
        return std::nullopt;

    std::optional<WebCore::ResourceResponseBase::Source> source;
    decoder >> source;
    if (!source)
        return std::nullopt;

    std::optional<WebCore::ResourceResponseBase::Type> type;
    decoder >> type;
    if (!type)
        return std::nullopt;

    std::optional<WebCore::ResourceResponseBase::Tainting> tainting;
    decoder >> tainting;
    if (!tainting)
        return std::nullopt;

    std::optional<String> proxyName;
    decoder >> proxyName;
    if (!proxyName)
        return std::nullopt;

    std::optional<WebCore::IPAddressSpace> ipAddressSpace;
    decoder >> ipAddressSpace;
    if (!ipAddressSpace)
        return std::nullopt;

    std::optional<uint32_t> rawFlags;
    decoder >> rawFlags;
    if (!rawFlags)
        return std::nullopt;
    auto flags = OptionSet<PersistedResponseFlag>::fromRaw(*rawFlags);

    return WebCore::ResourceResponseData {
        WTF::move(*url),
        WTF::move(*mimeType),
        *expectedContentLength,
        WTF::move(*textEncodingName),
        *httpStatusCode,
        WTF::move(*httpStatusText),
        WTF::move(*httpVersion),
        WTF::move(*httpHeaderFields),
        std::nullopt,
        *source,
        *type,
        *tainting,
        flags.contains(PersistedResponseFlag::IsRedirected),
        flags.contains(PersistedResponseFlag::UsedLegacyTLS) ? WebCore::UsedLegacyTLS::Yes : WebCore::UsedLegacyTLS::No,
        flags.contains(PersistedResponseFlag::WasPrivateRelayed) ? WebCore::WasPrivateRelayed::Yes : WebCore::WasPrivateRelayed::No,
        WTF::move(*proxyName),
        flags.contains(PersistedResponseFlag::IsRangeRequested),
        WTF::move(*certificateInfo),
        *ipAddressSpace,
        flags.contains(PersistedResponseFlag::RequestIncludesCredentials) ? WebCore::IncludesCredentials::Yes : WebCore::IncludesCredentials::No,
        { }
    };
}

} // namespace WTF::Persistence
