/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "OAuthFlowDetector.h"

#include <WebCore/RegistrableDomain.h>
#include <initializer_list>
#include <wtf/Borrow.h>
#include <wtf/text/StringView.h>

namespace WebKit {

// Scan query/fragment strings directly rather than calling WTF::queryParameters() to avoid
// heap allocations and percent-decoding on every committed navigation.
static bool hasParameterInKeyValueList(StringView list, std::initializer_list<ASCIILiteral> keys)
{
    if (list.isEmpty())
        return false;

    for (auto key : keys) {
        size_t start = 0;
        while (true) {
            auto position = list.find(key, start);
            if (position == notFound)
                break;
            size_t afterKey = position + key.length();
            if ((!position || list[position - 1] == '&') && afterKey < list.length() && list[afterKey] == '=')
                return true;
            start = position + 1;
        }
    }
    return false;
}

static bool hasOAuthStartParameter(const URL& url)
{
    return hasParameterInKeyValueList(url.query(), { "client_id"_s });
}

static bool hasOAuthCompletionParameter(const URL& url)
{
    static constexpr auto completionParams = { "code"_s, "access_token"_s, "id_token"_s };
    return hasParameterInKeyValueList(url.query(), completionParams)
        || hasParameterInKeyValueList(url.fragmentIdentifier(), completionParams);
}

void OAuthFlowDetector::didOpenAsPopup(const WebCore::Site& openerSite)
{
    if (!openerSite.isEmpty())
        m_popupOpenerSite = openerSite;
}

std::optional<WebCore::Site> OAuthFlowDetector::didCommitMainFrameNavigation(const URL& previousMainFrameURL, const Vector<URL>& redirectChain)
{
    Borrow borrowedRedirectChain = redirectChain;
    for (size_t i = 0; i < borrowedRedirectChain->size(); ++i) {
        const auto& url = borrowedRedirectChain[i];
        if (!url.protocolIs("https"_s)) {
            m_flowInfo = std::nullopt;
            return std::nullopt;
        }

        if (m_flowInfo) {
            if (m_flowInfo->navigationCount >= maxNavigationsFromStartToComplete)
                m_flowInfo = std::nullopt;
            else if (WebCore::RegistrableDomain { url } != m_flowInfo->providerSite.domain()) {
                if (hasOAuthCompletionParameter(url)) {
                    auto requestorSite = WTF::move(m_flowInfo->requestorSite);
                    m_flowInfo = std::nullopt;
                    return requestorSite;
                }
                if (m_popupOpenerSite)
                    m_flowInfo = std::nullopt;
            }
        }

        if (!m_flowInfo && hasOAuthStartParameter(url)) {
            WebCore::Site providerSite { url };
            if (providerSite.isEmpty())
                continue;

            std::optional<WebCore::Site> requestorSite;
            if (m_popupOpenerSite)
                requestorSite = *m_popupOpenerSite;
            else if (previousMainFrameURL.isValid() && previousMainFrameURL.protocolIsInHTTPFamily()) {
                WebCore::Site previousSite { previousMainFrameURL };
                if (!previousSite.isEmpty())
                    requestorSite = WTF::move(previousSite);
            } else if (i > 0) {
                WebCore::Site chainStartSite { borrowedRedirectChain[0] };
                if (!chainStartSite.isEmpty() && chainStartSite.domain() != providerSite.domain())
                    requestorSite = WTF::move(chainStartSite);
            }

            if (requestorSite)
                m_flowInfo = FlowInfo { WTF::move(providerSite), WTF::move(*requestorSite), 0 };
        }
    }

    if (m_flowInfo)
        ++m_flowInfo->navigationCount;

    return std::nullopt;
}

std::optional<WebCore::Site> OAuthFlowDetector::didClosePopupByScript()
{
    if (!m_flowInfo || !m_popupOpenerSite)
        return std::nullopt;

    auto requestorSite = WTF::move(m_flowInfo->requestorSite);
    m_flowInfo = std::nullopt;
    return requestorSite;
}

} // namespace WebKit
