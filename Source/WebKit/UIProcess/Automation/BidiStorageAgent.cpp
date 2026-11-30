/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "BidiStorageAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "AutomationProtocolObjects.h"
#include "BidiBrowserAgent.h"
#include "Logging.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProcessor.h"
#include "WebDriverBidiProtocolObjects.h"
#include "WebFrameProxy.h"
#include "WebPageProxy.h"
#include "WebsiteDataStore.h"
#include <JavaScriptCore/MathCommon.h>
#include <WebCore/Cookie.h>
#include <wtf/Borrow.h>
#include <wtf/Deque.h>
#include <wtf/StdLibExtras.h>
#include <wtf/WallTime.h>
#include <wtf/text/Base64.h>
#include <wtf/text/MakeString.h>

#if USE(SOUP)
#include <libsoup/soup.h>
#endif

namespace WebKit {

using namespace Inspector;
using BytesValue = Inspector::Protocol::BidiStorage::BytesValue;
using BytesValueType = Inspector::Protocol::BidiStorage::BytesValueType;
using CookieSameSitePolicy = Inspector::Protocol::BidiStorage::CookieSameSitePolicy;
using PartitionKey = Inspector::Protocol::BidiStorage::PartitionKey;
using ProtocolCookie = Inspector::Protocol::BidiStorage::Cookie;

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiStorageAgent);

BidiStorageAgent::BidiStorageAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_storageDomainDispatcher(BidiStorageBackendDispatcher::create(backendDispatcher, this))
{
}

BidiStorageAgent::~BidiStorageAgent() = default;

// MARK: Cookies.

// WebKit stores the Domain attribute of a domain cookie with a leading dot. The stored cookie's
// domain in https://httpwg.org/specs/rfc6265.html#storage-model has none.
static bool isDomainCookie(const WebCore::Cookie& cookie)
{
    return cookie.domain.startsWith('.');
}

static String domainForCookie(const WebCore::Cookie& cookie)
{
    if (isDomainCookie(cookie))
        return cookie.domain.substring(1);
    return cookie.domain;
}

// The byte length of the cookie as it would appear in a Cookie header. Like other implementations
// and the WPT tests, this counts the name and the value but not the "=" between them.
static uint64_t sizeForCookie(const WebCore::Cookie& cookie)
{
    return utf8Length(cookie.name) + utf8Length(cookie.value);
}

static CookieSameSitePolicy sameSiteForCookie(const WebCore::Cookie& cookie)
{
    switch (cookie.sameSite) {
    case WebCore::Cookie::SameSitePolicy::None:
        return CookieSameSitePolicy::None;
    case WebCore::Cookie::SameSitePolicy::Lax:
        return CookieSameSitePolicy::Lax;
    case WebCore::Cookie::SameSitePolicy::Strict:
        return CookieSameSitePolicy::Strict;
    }
    ASSERT_NOT_REACHED();
    return CookieSameSitePolicy::None;
}

// WebCore::Cookie::expires is in milliseconds since the epoch; network.Cookie's expiry is in seconds.
static std::optional<uint64_t> expiryForCookie(const WebCore::Cookie& cookie)
{
    if (cookie.session || !cookie.expires || !std::isfinite(*cookie.expires) || *cookie.expires < 0)
        return std::nullopt;
    return static_cast<uint64_t>(*cookie.expires / 1000);
}

Ref<ProtocolCookie> BidiStorageAgent::serializeCookie(const WebCore::Cookie& cookie)
{
    // FIXME: serialize a value that is not valid UTF-8 as base64. WebCore::Cookie keeps the value as a String,
    // so the original bytes are not available here.
    auto value = BytesValue::create()
        .setType(BytesValueType::String)
        .setValue(cookie.value)
        .release();

    auto result = ProtocolCookie::create()
        .setName(cookie.name)
        .setValue(WTF::move(value))
        .setDomain(domainForCookie(cookie))
        .setPath(cookie.path)
        .setSize(static_cast<int>(std::min<uint64_t>(sizeForCookie(cookie), std::numeric_limits<int>::max())))
        .setHttpOnly(cookie.httpOnly)
        .setSecure(cookie.secure)
        .setSameSite(sameSiteForCookie(cookie))
        .release();

    if (auto expiry = expiryForCookie(cookie))
        result->setExpiry(static_cast<double>(*expiry));

    return result;
}

// MARK: Cookie filters.

static std::optional<String> stringMember(const JSON::Object& object, const String& name, bool& isInvalid)
{
    RefPtr value = object.getValue(name);
    if (!value)
        return std::nullopt;
    auto string = value->asString();
    if (string.isNull())
        isInvalid = true;
    return string;
}

static std::optional<bool> booleanMember(const JSON::Object& object, const String& name, bool& isInvalid)
{
    RefPtr value = object.getValue(name);
    if (!value)
        return std::nullopt;
    auto boolean = value->asBoolean();
    if (!boolean)
        isInvalid = true;
    return boolean;
}

// A js-uint: an integer from 0 to 2^53 - 1.
static std::optional<uint64_t> unsignedIntegerMember(const JSON::Object& object, const String& name, bool& isInvalid)
{
    RefPtr value = object.getValue(name);
    if (!value)
        return std::nullopt;
    auto number = WebDriverBidiProcessor::integerValue(*value, 0, JSC::maxSafeInteger());
    if (!number) {
        isInvalid = true;
        return std::nullopt;
    }
    return static_cast<uint64_t>(*number);
}

// https://w3c.github.io/webdriver-bidi/#deserialize-protocol-bytes
static Inspector::Protocol::ErrorStringOr<Vector<uint8_t>> deserializeProtocolBytes(const JSON::Value& protocolBytes)
{
    RefPtr object = protocolBytes.asObject();
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!object, InvalidParameter);

    auto type = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<BytesValueType>(object->getString("type"_s));
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!type, InvalidParameter);

    auto value = object->getString("value"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(value.isNull(), InvalidParameter);

    switch (*type) {
    case BytesValueType::String:
        return utf8Bytes(value);
    case BytesValueType::Base64: {
        // https://infra.spec.whatwg.org/#forgiving-base64-decode, as for atob().
        auto bytes = base64Decode(value, { Base64DecodeOption::ValidatePadding, Base64DecodeOption::IgnoreWhitespace });
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!bytes, InvalidParameter, "value is not valid base64"_s);
        return WTF::move(*bytes);
    }
    }

    SYNC_FAIL_WITH_PREDEFINED_ERROR(InvalidParameter);
}

Inspector::Protocol::ErrorStringOr<BidiCookieFilter> BidiCookieFilter::fromProtocol(const RefPtr<JSON::Object>& protocolFilter)
{
    BidiCookieFilter filter;
    if (!protocolFilter)
        return filter;

    bool isInvalid = false;
    filter.name = stringMember(*protocolFilter, "name"_s, isInvalid);
    filter.domain = stringMember(*protocolFilter, "domain"_s, isInvalid);
    filter.path = stringMember(*protocolFilter, "path"_s, isInvalid);
    filter.size = unsignedIntegerMember(*protocolFilter, "size"_s, isInvalid);
    filter.httpOnly = booleanMember(*protocolFilter, "httpOnly"_s, isInvalid);
    filter.secure = booleanMember(*protocolFilter, "secure"_s, isInvalid);
    filter.expiry = unsignedIntegerMember(*protocolFilter, "expiry"_s, isInvalid);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(isInvalid, InvalidParameter);

    if (auto sameSite = stringMember(*protocolFilter, "sameSite"_s, isInvalid)) {
        SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(isInvalid, InvalidParameter);
        filter.sameSite = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<CookieSameSitePolicy>(*sameSite);
        SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!filter.sameSite, InvalidParameter);
    }

    if (RefPtr value = protocolFilter->getValue("value"_s)) {
        auto bytes = deserializeProtocolBytes(*value);
        if (!bytes)
            return makeUnexpected(bytes.error());
        filter.value = WTF::move(*bytes);
    }

    return filter;
}

bool BidiCookieFilter::matches(const WebCore::Cookie& cookie) const
{
    if (name && *name != cookie.name)
        return false;
    if (value && *value != utf8Bytes(cookie.value))
        return false;
    if (domain && *domain != domainForCookie(cookie))
        return false;
    if (path && *path != cookie.path)
        return false;
    if (size && *size != sizeForCookie(cookie))
        return false;
    if (httpOnly && *httpOnly != cookie.httpOnly)
        return false;
    if (secure && *secure != cookie.secure)
        return false;
    if (sameSite && *sameSite != sameSiteForCookie(cookie))
        return false;
    if (expiry && *expiry != expiryForCookie(cookie))
        return false;
    return true;
}

// MARK: Storage partitions.

Ref<API::HTTPCookieStore> BidiStoragePartition::cookieStore() const
{
    return protect(dataStore.get())->cookieStore();
}

// WebKit keeps one cookie store per user context and does not partition it by origin, so a storageKey
// sourceOrigin is a WebKit choice rather than a separate store: the partition holds the cookies whose
// domain domain-matches the origin's host (https://httpwg.org/specs/rfc6265.html#domain-matching), which
// is what WPT's test_partition_source_origin expects. Only the host is compared: an http: origin also
// gets Secure cookies, and the path is not looked at. Cookie::partitionKey is not looked at either, so
// partitioned cookies are returned whatever top-level site they were set under.
// Takes the stored cookie, where a domain cookie's domain has a leading dot.
bool BidiStoragePartition::containsCookie(const WebCore::Cookie& cookie) const
{
    if (sourceOriginHost.isNull())
        return true;

    auto cookieDomain = domainForCookie(cookie);
    if (equalIgnoringASCIICase(sourceOriginHost, cookieDomain))
        return true;
    if (!isDomainCookie(cookie))
        return false;
    return sourceOriginHost.length() > cookieDomain.length()
        && sourceOriginHost.endsWithIgnoringASCIICase(cookieDomain)
        && sourceOriginHost[sourceOriginHost.length() - cookieDomain.length() - 1] == '.';
}

Inspector::Protocol::ErrorStringOr<BidiStoragePartition> BidiStorageAgent::resolveStoragePartition(const RefPtr<JSON::Object>& partitionSpec)
{
    RefPtr session = m_session;
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    auto& browserAgent = session->bidiProcessor().browserAgent();
    auto partitionKey = PartitionKey::create().release();

    if (partitionSpec) {
        auto type = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<Inspector::Protocol::BidiStorage::PartitionDescriptorType>(partitionSpec->getString("type"_s));
        SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!type, InvalidParameter);

        if (*type == Inspector::Protocol::BidiStorage::PartitionDescriptorType::Context) {
            RefPtr contextValue = partitionSpec->getValue("context"_s);
            SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!contextValue, InvalidParameter);
            auto context = contextValue->asString();
            SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(context.isNull(), InvalidParameter);

            // https://w3c.github.io/webdriver-bidi/#get-a-navigable. The context may be a child frame in another
            // web process with site isolation; the frame's page, and so its data store, is known in the UI process.
            SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(context.isEmpty(), FrameNotFound);
            auto handles = session->extractBrowsingContextHandles(context);
            SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!handles, FrameNotFound);
            // extractBrowsingContextHandles() has already checked that a child frame exists and belongs to the page.
            RefPtr page = session->webPageProxyForHandle(handles->first);
            SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, FrameNotFound);

            // The navigable's storage partition is its user context's cookie store, which WebKit does not partition by origin.
            partitionKey->setUserContext(browserAgent.userContextForPage(*page));
            return BidiStoragePartition { protect(page->websiteDataStore()), WTF::move(partitionKey), { } };
        }
    }

    // The default values for storage partition key attributes are { userContext: "default" }. There are no
    // required partition key attributes. sourceOrigin has no default: when given, it is kept in the key and
    // limits the partition to that origin's cookies.
    String userContext = "default"_s;
    String sourceOrigin;
    if (partitionSpec) {
        if (RefPtr userContextValue = partitionSpec->getValue("userContext"_s)) {
            userContext = userContextValue->asString();
            SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(userContext.isNull(), InvalidParameter);
        }
        if (RefPtr sourceOriginValue = partitionSpec->getValue("sourceOrigin"_s)) {
            sourceOrigin = sourceOriginValue->asString();
            SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(sourceOrigin.isNull(), InvalidParameter);
        }
    }

    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session->isValidUserContext(userContext), NoSuchUserContext);
    RefPtr dataStore = browserAgent.dataStoreForUserContext(userContext);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!dataStore, NoSuchStoragePartition);

    String sourceOriginHost;
    if (!sourceOrigin.isNull()) {
        URL sourceOriginURL { sourceOrigin };
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!sourceOriginURL.isValid() || sourceOriginURL.host().isEmpty(), InvalidParameter, "sourceOrigin is not a valid origin"_s);
        sourceOriginHost = sourceOriginURL.host().toString();
        // The key holds the serialization of the parsed origin, not the string as given.
        partitionKey->setSourceOrigin(sourceOriginURL.protocolHostAndPort());
    }

    partitionKey->setUserContext(userContext);
    return BidiStoragePartition { dataStore.releaseNonNull(), WTF::move(partitionKey), WTF::move(sourceOriginHost) };
}

// MARK: Inspector::BidiStorageDispatcherHandler methods.

// https://w3c.github.io/webdriver-bidi/#command-storage-getCookies
void BidiStorageAgent::getCookies(RefPtr<JSON::Object>&& optionalFilter, RefPtr<JSON::Object>&& optionalPartition, Inspector::CommandCallbackOf<Ref<JSON::ArrayOf<ProtocolCookie>>, Ref<PartitionKey>>&& callback)
{
    auto filter = BidiCookieFilter::fromProtocol(optionalFilter);
    if (!filter) {
        callback(makeUnexpected(filter.error()));
        return;
    }

    auto partition = resolveStoragePartition(optionalPartition);
    if (!partition) {
        callback(makeUnexpected(partition.error()));
        return;
    }

    Ref cookieStore = partition->cookieStore();
    cookieStore->cookies([callback = WTF::move(callback), filter = WTF::move(*filter), partition = WTF::move(*partition)](Vector<WebCore::Cookie>&& storedCookies) mutable {
        auto cookies = JSON::ArrayOf<ProtocolCookie>::create();
        for (const auto& cookie : borrow(storedCookies)) {
            if (partition.containsCookie(cookie) && filter.matches(cookie))
                cookies->addItem(serializeCookie(cookie));
        }
        callback({ { WTF::move(cookies), WTF::move(partition.partitionKey) } });
    });
}

// WebCore::Cookie keeps the value as a String, which can't round-trip bytes that are not valid UTF-8.
static std::optional<String> cookieValueFromBytes(std::span<const uint8_t> bytes)
{
    if (bytes.empty())
        return emptyString();
    auto value = String::fromUTF8(bytes);
    if (value.isNull())
        return std::nullopt;
    return value;
}

static WebCore::Cookie::SameSitePolicy webCoreSameSitePolicy(CookieSameSitePolicy sameSite)
{
    switch (sameSite) {
    case CookieSameSitePolicy::Strict:
        return WebCore::Cookie::SameSitePolicy::Strict;
    case CookieSameSitePolicy::Lax:
        return WebCore::Cookie::SameSitePolicy::Lax;
    case CookieSameSitePolicy::None:
        return WebCore::Cookie::SameSitePolicy::None;
    case CookieSameSitePolicy::Default:
        // FIXME: WebCore::Cookie has no way to leave the same-site policy unset (https://webkit.org/b/332703), so a
        // cookie with an omitted or "default" sameSite gets the policy the port applies to a cookie without the
        // attribute, and storage.getCookies reports that policy rather than "default".
#if USE(SOUP)
        // libsoup treats a cookie without SameSite as Lax, and refuses SameSite=None without Secure.
        return WebCore::Cookie::SameSitePolicy::Lax;
#else
        return WebCore::Cookie::SameSitePolicy::None;
#endif
    }
    ASSERT_NOT_REACHED();
    return WebCore::Cookie::SameSitePolicy::None;
}

// The cookie is created with a Domain attribute, which makes it a domain cookie
// (https://httpwg.org/specs/rfc6265.html#storage-model, step 6). WebKit stores those with a leading dot.
// A domain cookie for an IP address only matches that address, so it's stored without the dot.
// The domain is lowercased, as the Domain attribute is (https://httpwg.org/specs/rfc6265.html#sane-domain).
static String storedDomainForCookieDomain(const String& domain)
{
    auto lowercaseDomain = domain.convertToASCIILowercase();
    if (lowercaseDomain.startsWith('.') || URL::hostIsIPAddress(lowercaseDomain))
        return lowercaseDomain;
    return makeString('.', lowercaseDomain);
}

// https://httpwg.org/specs/rfc6265bis.html#name-cookie-lifetime-limits
static constexpr Seconds maximumCookieLifetime = 400 * 24_h;

// https://w3c.github.io/webdriver-bidi/#type-storage-PartialCookie
static Inspector::Protocol::ErrorStringOr<WebCore::Cookie> cookieFromPartialCookie(const JSON::Object& partialCookie)
{
    bool isInvalid = false;
    auto name = stringMember(partialCookie, "name"_s, isInvalid);
    auto domain = stringMember(partialCookie, "domain"_s, isInvalid);
    auto path = stringMember(partialCookie, "path"_s, isInvalid);
    auto httpOnly = booleanMember(partialCookie, "httpOnly"_s, isInvalid);
    auto secure = booleanMember(partialCookie, "secure"_s, isInvalid);
    auto expiry = unsignedIntegerMember(partialCookie, "expiry"_s, isInvalid);
    auto sameSite = stringMember(partialCookie, "sameSite"_s, isInvalid);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(isInvalid, InvalidParameter);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!name, InvalidParameter, "cookie.name is required"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!domain || domain->isEmpty(), InvalidParameter, "cookie.domain is required"_s);

    RefPtr protocolValue = partialCookie.getValue("value"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!protocolValue, InvalidParameter, "cookie.value is required"_s);
    auto valueBytes = deserializeProtocolBytes(*protocolValue);
    if (!valueBytes)
        return makeUnexpected(valueBytes.error());

    auto borrowedValueBytes = borrow(*valueBytes);
    auto value = cookieValueFromBytes(borrowedValueBytes->span());
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!value, UnableToSetCookie, "cookie.value is not valid UTF-8"_s);

    WebCore::Cookie cookie;
    cookie.name = WTF::move(*name);
    cookie.value = WTF::move(*value);
    cookie.domain = storedDomainForCookieDomain(*domain);
    cookie.path = path ? WTF::move(*path) : String("/"_s);
    cookie.httpOnly = httpOnly.value_or(false);
    cookie.secure = secure.value_or(false);

    auto sameSitePolicy = CookieSameSitePolicy::Default;
    if (sameSite) {
        auto parsedSameSite = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<CookieSameSitePolicy>(*sameSite);
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!parsedSameSite, InvalidParameter, "cookie.sameSite must be \"strict\", \"lax\", \"none\" or \"default\""_s);
        sameSitePolicy = *parsedSameSite;
    }
    cookie.sameSite = webCoreSameSitePolicy(sameSitePolicy);

    // Without an expiry the cookie is a session cookie. WebCore::Cookie::expires is in milliseconds. Like a
    // Set-Cookie header, the expiry is limited to 400 days from now.
    auto now = WallTime::now();
    if (expiry) {
        auto latestExpiry = (now + maximumCookieLifetime).secondsSinceEpoch().milliseconds();
        cookie.expires = std::min(static_cast<double>(*expiry) * 1000.0, latestExpiry);
    } else
        cookie.session = true;

    cookie.created = now.secondsSinceEpoch().milliseconds();

    // The cookie is always unpartitioned: Cookie::partitionKey stays empty. storage.PartialCookie has no way to
    // ask for a partitioned (CHIPS) cookie.
    // FIXME (https://webkit.org/b/333557): support partitioned cookies, for example through a vendor-prefixed partition key attribute.
    return cookie;
}

// https://w3c.github.io/webdriver-bidi/#command-storage-setCookie
void BidiStorageAgent::setCookie(Ref<JSON::Object>&& protocolCookie, RefPtr<JSON::Object>&& optionalPartition, Inspector::CommandCallback<Ref<PartitionKey>>&& callback)
{
    // Parse the cookie first, so that a malformed cookie is reported as invalid argument whatever the partition.
    auto cookie = cookieFromPartialCookie(protocolCookie.get());
    if (!cookie) {
        callback(makeUnexpected(cookie.error()));
        return;
    }

    auto partition = resolveStoragePartition(optionalPartition);
    if (!partition) {
        callback(makeUnexpected(partition.error()));
        return;
    }

    // A storageKey partition with a sourceOrigin holds only the cookies whose domain domain-matches the
    // origin's host (see BidiStoragePartition::containsCookie()). Refuse a cookie outside it, so that
    // storage.getCookies on the same partition always returns what storage.setCookie stored.
    // FIXME (https://webkit.org/b/333557): other implementations treat sourceOrigin as the top-level site of a
    // partitioned (CHIPS) cookie rather than as a filter on the cookie's domain.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!partition->containsCookie(*cookie), UnableToSetCookie, "cookie.domain does not domain-match the partition's sourceOrigin"_s);

#if USE(SOUP)
    // soup_cookie_jar_add_cookie_full() refuses SameSite=None without Secure since libsoup 3.4.0.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(cookie->sameSite == WebCore::Cookie::SameSitePolicy::None && !cookie->secure && soup_check_version(3, 4, 0), UnableToSetCookie, "libsoup refuses a cookie with sameSite none that is not secure"_s);
#endif

    // FIXME: report "unable to set cookie" when the cookie store rejects the cookie. API::HTTPCookieStore::setCookies
    // does not say whether it stored it, and the ports refuse different cookies: both refuse a value with a line
    // break or over 4096 bytes; libsoup also refuses __Host- cookies (the Domain attribute is always set), __Secure-
    // cookies without Secure and public suffixes; Cocoa also refuses an empty name
    // (https://webkit.org/b/332706). Checking https://httpwg.org/specs/rfc6265bis.html#name-storage-model up front
    // would give the same result on every port.
    Vector<WebCore::Cookie> cookiesToSet;
    cookiesToSet.append(WTF::move(*cookie));

    Ref cookieStore = partition->cookieStore();
    cookieStore->setCookies(WTF::move(cookiesToSet), [callback = WTF::move(callback), partitionKey = WTF::move(partition->partitionKey)] mutable {
        callback({ WTF::move(partitionKey) });
    });
}

static void deleteCookiesSequentially(RefPtr<API::HTTPCookieStore> store, Deque<WebCore::Cookie> cookies, Ref<PartitionKey> partitionKey, Inspector::CommandCallback<Ref<PartitionKey>> callback)
{
    if (cookies.isEmpty()) {
        callback({ partitionKey });
        return;
    }
    WebCore::Cookie cookie = cookies.takeFirst();
    store->deleteCookie(cookie, [store, cookies = WTF::move(cookies), partitionKey = WTF::move(partitionKey), callback = WTF::move(callback)] mutable {
        deleteCookiesSequentially(store, WTF::move(cookies), partitionKey, WTF::move(callback));
    });
}

// FIXME: deleteCookies is being reworked in https://bugs.webkit.org/show_bug.cgi?id=288112.
void BidiStorageAgent::deleteCookies(RefPtr<JSON::Object>&& optionalFilter, RefPtr<JSON::Object>&& optionalPartition, Inspector::CommandCallback<Ref<PartitionKey>>&& callback)
{
    auto filter = BidiCookieFilter::fromProtocol(optionalFilter);
    if (!filter) {
        callback(makeUnexpected(filter.error()));
        return;
    }

    auto partition = resolveStoragePartition(optionalPartition);
    if (!partition) {
        callback(makeUnexpected(partition.error()));
        return;
    }

    Ref cookieStore = partition->cookieStore();
    cookieStore->cookies([callback = WTF::move(callback), filter = WTF::move(*filter), partition = WTF::move(*partition), cookieStore](Vector<WebCore::Cookie>&& fetchedCookies) mutable {
        Deque<WebCore::Cookie> toDelete;

        for (auto& cookie : borrow(fetchedCookies)) {
            if (partition.containsCookie(cookie) && filter.matches(cookie))
                toDelete.append(cookie);
        }

        if (toDelete.isEmpty()) {
            callback({ WTF::move(partition.partitionKey) });
            return;
        }

        LOG(Automation, "deleteCookies: %zu cookies matched; deleting one-by-one.", toDelete.size());
        deleteCookiesSequentially(WTF::move(cookieStore), WTF::move(toDelete), WTF::move(partition.partitionKey), WTF::move(callback));
    });
}

}

#endif // ENABLE(WEBDRIVER_BIDI)
