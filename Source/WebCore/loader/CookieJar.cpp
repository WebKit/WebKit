/*
 * Copyright (C) 2012-2025 Apple Inc. All rights reserved.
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
#include "CookieJar.h"

#include "CacheValidation.h"
#include "Cookie.h"
#include "CookieRequestHeaderFieldProxy.h"
#include "CookieStorageSession.h"
#include "CookieStoreGetOptions.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "HTTPCookieAcceptPolicy.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "NetworkingContext.h"
#include "PlatformStrategies.h"
#include "StorageSessionProvider.h"
#include <optional>
#include <wtf/CompletionHandler.h>
#include <wtf/SystemTracing.h>

#if HAVE(LOCALHOST_TIED_TO_LOOPBACK)
#include "SecurityOrigin.h"
#endif

namespace WebCore {

Ref<CookieJar> CookieJar::create(Ref<StorageSessionProvider>&& storageSessionProvider)
{
    return adoptRef(*new CookieJar(WTF::move(storageSessionProvider)));
}

IncludeSecureCookies CookieJar::shouldIncludeSecureCookies(const URL& url)
{
#if HAVE(LOCALHOST_TIED_TO_LOOPBACK)
    return shouldTreatAsPotentiallyTrustworthy(url) ? IncludeSecureCookies::Yes : IncludeSecureCookies::No;
#else
    return url.protocolIs("https"_s) ? IncludeSecureCookies::Yes : IncludeSecureCookies::No;
#endif
}

SameSiteInfo CookieJar::sameSiteInfo(const Document& document, IsForDOMCookieAccess isAccessForDOM)
{
    RefPtr frame = document.frame();
    if (frame && frame->loader().client().isRemoteWorkerFrameLoaderClient()) {
        RegistrableDomain domain(document.securityOrigin().data());
        return { domain.matches(document.firstPartyForCookies()), false, true };
    }

    if (RefPtr loader = document.loader())
        return SameSiteInfo::create(loader->request(), isAccessForDOM);
    return { };
}

CookieJar::CookieJar(Ref<StorageSessionProvider>&& storageSessionProvider)
    : m_storageSessionProvider(WTF::move(storageSessionProvider))
{
}

CookieJar::~CookieJar() = default;

CookieRequestHeaderFieldProxy CookieJar::cookieRequestHeaderFieldProxy(const Document& document, const URL& url)
{
    TraceScope scope(FetchCookiesStart, FetchCookiesEnd);

    auto pageID = document.pageID();
    std::optional<FrameIdentifier> frameID;
    if (auto* frame = document.frame())
        frameID = frame->frameID();

    return { document.firstPartyForCookies(), sameSiteInfo(document), url, frameID, pageID, shouldIncludeSecureCookies(url) };
}

bool CookieJar::cookiesEnabled(Document& document)
{
    auto cookieURL = document.cookieURL();
    if (cookieURL.isEmpty())
        return false;

    if (m_storageSessionProvider->storageSession())
        return true;

    ASSERT_NOT_REACHED();
    return false;
}

void CookieJar::remoteCookiesEnabled(const Document&, CompletionHandler<void(bool)>&& completionHandler) const
{
    completionHandler(false);
}

RefPtr<StringImpl> CookieJar::cookieRequestHeaderFieldValue(Document& document, const URL& url) const
{
    auto result = cookieRequestHeaderFieldValue(document.firstPartyForCookies(), sameSiteInfo(document), url, shouldIncludeSecureCookies(url));
    if (result.second == SecureCookiesAccessed::Yes)
        document.setSecureCookiesAccessed();
    return result.first;
}

#if PLATFORM(COCOA)

RefPtr<StringImpl> CookieJar::cookies(Document& document, const URL& url) const
{
    TraceScope scope(FetchCookiesStart, FetchCookiesEnd);

    auto includeSecureCookies = shouldIncludeSecureCookies(url);

    CheckedPtr session = m_storageSessionProvider->storageSession();
    if (!session) {
        ASSERT_NOT_REACHED();
        return { };
    }

    auto result = session->cookiesForDOM(document.firstPartyForCookies(), sameSiteInfo(document, IsForDOMCookieAccess::Yes), url, includeSecureCookies, ThirdPartyCookieBlockingDecision::None, nullptr);
    if (result.second)
        document.setSecureCookiesAccessed();

    return result.first;
}

void CookieJar::setCookies(Document& document, const URL& url, StringImpl* cookieString)
{
    if (CheckedPtr session = m_storageSessionProvider->storageSession())
        session->setCookiesFromDOM(document.firstPartyForCookies(), sameSiteInfo(document, IsForDOMCookieAccess::Yes), url, cookieString, ThirdPartyCookieBlockingDecision::None, std::nullopt, nullptr);
    else
        ASSERT_NOT_REACHED();
}

std::pair<RefPtr<StringImpl>, SecureCookiesAccessed> CookieJar::cookieRequestHeaderFieldValue(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, IncludeSecureCookies includeSecureCookies) const
{
    if (CheckedPtr session = m_storageSessionProvider->storageSession()) {
        std::pair<RefPtr<StringImpl>, bool> result = session->cookieRequestHeaderFieldValue(firstParty, sameSiteInfo, url, includeSecureCookies, ThirdPartyCookieBlockingDecision::None, nullptr);
        return { result.first, result.second ? SecureCookiesAccessed::Yes : SecureCookiesAccessed::No };
    }

    ASSERT_NOT_REACHED();
    return { };
}

std::optional<SHA1::Digest> CookieJar::cookieRequestHeaderFieldValueDigest(const URL& firstParty, const SameSiteInfo& sameSiteInfo, const URL& url, IncludeSecureCookies includeSecureCookies) const
{
    if (CheckedPtr session = m_storageSessionProvider->storageSession())
        return computeCookieHeaderDigestForVary(session->cookieRequestHeaderFieldValue(firstParty, sameSiteInfo, url, includeSecureCookies, ThirdPartyCookieBlockingDecision::None, nullptr).first);

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

bool CookieJar::getRawCookies(Document& document, const URL& url, Vector<Cookie>& cookies) const
{
    if (CheckedPtr session = m_storageSessionProvider->storageSession())
        return session->getRawCookies(document.firstPartyForCookies(), sameSiteInfo(document), url, ThirdPartyCookieBlockingDecision::None, nullptr, cookies);

    ASSERT_NOT_REACHED();
    return false;
}

void CookieJar::setRawCookie(const Document&, const URL&, const Cookie& cookie, ShouldPartitionCookie)
{
    if (CheckedPtr session = m_storageSessionProvider->storageSession())
        session->setCookie(cookie);
    else
        ASSERT_NOT_REACHED();
}

void CookieJar::deleteCookie(const Document& document, const URL& url, StringImpl* cookieName, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = m_storageSessionProvider->storageSession())
        session->deleteCookie(document.firstPartyForCookies(), url, cookieName, nullptr, WTF::move(completionHandler));
    else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

#else // PLATFORM(COCOA)

RefPtr<StringImpl> CookieJar::cookies(Document&, const URL&) const
{
    ASSERT_NOT_REACHED();
    return { };
}

void CookieJar::setCookies(Document&, const URL&, StringImpl*)
{
    ASSERT_NOT_REACHED();
}

std::pair<RefPtr<StringImpl>, SecureCookiesAccessed> CookieJar::cookieRequestHeaderFieldValue(const URL&, const SameSiteInfo&, const URL&, IncludeSecureCookies) const
{
    ASSERT_NOT_REACHED();
    return { };
}

std::optional<SHA1::Digest> CookieJar::cookieRequestHeaderFieldValueDigest(const URL&, const SameSiteInfo&, const URL&, IncludeSecureCookies) const
{
    ASSERT_NOT_REACHED();
    return std::nullopt;
}

bool CookieJar::getRawCookies(Document&, const URL&, Vector<Cookie>&) const
{
    ASSERT_NOT_REACHED();
    return false;
}

void CookieJar::setRawCookie(const Document&, const URL&, const Cookie&, ShouldPartitionCookie)
{
    ASSERT_NOT_REACHED();
}

void CookieJar::deleteCookie(const Document&, const URL&, StringImpl*, CompletionHandler<void()>&& completionHandler)
{
    ASSERT_NOT_REACHED();
    completionHandler();
}

#endif // PLATFORM(COCOA)

void CookieJar::getCookiesAsync(Document&, const URL&, const CookieStoreGetOptions&, CompletionHandler<void(std::optional<Vector<Cookie>>&&)>&& completionHandler) const
{
    completionHandler(std::nullopt);
}

void CookieJar::setCookieAsync(Document&, const URL&, const Cookie&, CompletionHandler<void(bool)>&& completionHandler) const
{
    completionHandler(false);
}

#if HAVE(COOKIE_CHANGE_LISTENER_API)
void CookieJar::addChangeListener(const WebCore::Document&, const CookieChangeListener&)
{
}

void CookieJar::removeChangeListener(StringImpl*, const CookieChangeListener&)
{
}
#endif

} // namespace WebCore
