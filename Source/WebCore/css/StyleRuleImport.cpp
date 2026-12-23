/*
 * (C) 1999-2003 Lars Knoll (knoll@kde.org)
 * (C) 2002-2003 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2002-2025 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *>
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "StyleRuleImport.h"

#include "CSSStyleResource.h"
#include "CSSStyleSheet.h"
#include "CachedCSSStyleSheet.h"
#include "CachedResourceRequest.h"
#include "CachedResourceRequestInitiatorTypes.h"
#include "DocumentPage.h"
#include "DocumentResourceLoader.h"
#include "GCAllocation.h"
#include "MediaList.h"
#include "NodeInlines.h"
#include "SecurityOrigin.h"
#include "StyleSheetContents.h"
#include <wtf/StdLibExtras.h>

namespace WebCore {
DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(StyleRuleImport);

Ref<StyleRuleImport> StyleRuleImport::create(CSS::URL&& url, MQ::MediaQueryList&& mediaQueries, std::optional<CascadeLayerName>&& cascadeLayerName, SupportsCondition&& supportsCondition)
{
    return adoptRef(*new StyleRuleImport(WTF::move(url), WTF::move(mediaQueries), WTF::move(cascadeLayerName), WTF::move(supportsCondition)));
}

StyleRuleImport::StyleRuleImport(CSS::URL&& url, MQ::MediaQueryList&& mediaQueries, std::optional<CascadeLayerName>&& cascadeLayerName, SupportsCondition&& supportsCondition)
    : StyleRuleBase(StyleRuleType::Import)
    , m_styleSheetClient(*this)
    , m_url(WTF::move(url))
    , m_mediaQueries(MQ::makeShared(WTF::move(mediaQueries)))
    , m_cascadeLayerName(WTF::move(cascadeLayerName))
    , m_supportsCondition(WTF::move(supportsCondition))
{
}

void StyleRuleImport::cancelLoad()
{
    if (!isLoading())
        return;

    m_loading = false;
    if (m_parentStyleSheet)
        protect(m_parentStyleSheet)->checkLoaded();
}

StyleRuleImport::~StyleRuleImport()
{
    if (isInGCDestructor()) {
        if (m_styleSheet) {
            deferUntilAfterSweep([styleSheet = WTF::move(m_styleSheet)] {
                styleSheet->clearOwnerRule();
            });
        }
        CachedResource::removeClientsDestroyedByGCAfterSweep(WTF::move(m_cachedSheet));
        return;
    }
    if (m_styleSheet)
        m_styleSheet->clearOwnerRule();
    if (m_cachedSheet)
        protect(m_cachedSheet)->removeClient(protect(m_styleSheetClient));
}

void StyleRuleImport::setCSSStyleSheet(const String& href, const URL& baseURL, ASCIILiteral charset, const CachedCSSStyleSheet& cachedStyleSheet)
{
    if (m_styleSheet)
        m_styleSheet->clearOwnerRule();

    CSSParserContext context = m_parentStyleSheet ? m_parentStyleSheet->parserContext() : HTMLStandardMode;
    context.charset = charset;
    if (!baseURL.isNull()) {
        context.baseURL = baseURL;
        context.isExternalStyleSheet = true;
        context.referrerPolicy = cachedStyleSheet.referrerPolicy();
    }

    Document* document = m_parentStyleSheet ? m_parentStyleSheet->singleOwnerDocument() : nullptr;
    m_styleSheet = StyleSheetContents::create(this, href, context);
    if ((m_parentStyleSheet && m_parentStyleSheet->loadedFromOpaqueSource() == LoadedFromOpaqueSource::Yes) || !cachedStyleSheet.isCORSSameOrigin())
        m_styleSheet->setAsLoadedFromOpaqueSource();

    RefPtr securityOrigin = document ? &document->securityOrigin() : nullptr;
    bool parseSucceeded = protect(m_styleSheet)->parseAuthorStyleSheet(cachedStyleSheet, securityOrigin.get());

    m_loading = false;

    if (m_parentStyleSheet) {
        if (parseSucceeded)
            protect(m_parentStyleSheet)->notifyLoadedSheet(&cachedStyleSheet);
        else
            m_parentStyleSheet->setLoadErrorOccured();
        protect(m_parentStyleSheet)->checkLoaded();
    }
}

bool StyleRuleImport::isLoading() const
{
    return m_loading || (m_styleSheet && m_styleSheet->isLoading());
}

void StyleRuleImport::requestStyleSheet()
{
    if (!m_parentStyleSheet)
        return;
    if (!supportsMatches())
        return;
    auto* document = m_parentStyleSheet->singleOwnerDocument();
    if (!document)
        return;
    RefPtr page = document->page();
    if (!page)
        return;

    URL absURL;
    if (!m_parentStyleSheet->baseURL().isNull())
        absURL = URL(m_parentStyleSheet->baseURL(), m_url.specified.impl());
    else
        absURL = document->encodingParseURL(m_url.specified);

    // Check for a cycle in our import chain. If we encounter a stylesheet
    // in our parent chain with the same URL, then just bail.
    RefPtr rootSheet = m_parentStyleSheet;
    for (RefPtr sheet = m_parentStyleSheet; sheet; sheet = sheet->parentStyleSheet()) {
        if (equalIgnoringFragmentIdentifier(absURL, sheet->baseURL())
            || equalIgnoringFragmentIdentifier(absURL, document->encodingParseURL(sheet->originalURL())))
            return;
        rootSheet = sheet;
    }

    if (m_cachedSheet)
        protect(m_cachedSheet)->removeClient(protect(m_styleSheetClient));
    if (m_parentStyleSheet->isUserStyleSheet()) {
        ResourceLoaderOptions options {
            SendCallbackPolicy::DoNotSendCallbacks,
            ContentSniffingPolicy::SniffContent,
            DataBufferingPolicy::BufferData,
            StoredCredentialsPolicy::Use,
            ClientCredentialPolicy::MayAskClientForCredentials,
            FetchOptions::Credentials::Include,
            SecurityCheckPolicy::SkipSecurityCheck,
            FetchOptions::Mode::NoCors,
            CertificateInfoPolicy::DoNotIncludeCertificateInfo,
            ContentSecurityPolicyImposition::SkipPolicyCheck,
            DefersLoadingPolicy::AllowDefersLoading,
            CachingPolicy::AllowCaching
        };
        options.loadedFromOpaqueSource = m_parentStyleSheet->loadedFromOpaqueSource();

        CachedResourceRequest request(WTF::move(absURL), options, std::nullopt, String(m_parentStyleSheet->charset()));
        request.setInitiatorType(cachedResourceRequestInitiatorTypes().css);
        m_cachedSheet = protect(document->cachedResourceLoader())->requestUserCSSStyleSheet(*page, WTF::move(request));
    } else {
        auto* ownerNode = rootSheet->singleOwnerNode();
        auto options = CSS::styleResourceLoaderOptions(ownerNode && ownerNode->isInUserAgentShadowTree());
        auto request = CSS::createStyleResourceRequest(*document, absURL, m_url.modifiers, m_parentStyleSheet->parserContext().provenance(), FetchOptions::Mode::NoCors, options);
        request.setCharset(m_parentStyleSheet->charset());
        if (auto result = protect(document->cachedResourceLoader())->requestCSSStyleSheet(WTF::move(request)))
            m_cachedSheet = WTF::move(result.value());
        else
            m_cachedSheet = nullptr;
    }
    if (m_cachedSheet) {
        // if the import rule is issued dynamically, the sheet may be
        // removed from the pending sheet count, so let the doc know
        // the sheet being imported is pending.
        if (m_parentStyleSheet && m_parentStyleSheet->loadCompleted() && rootSheet == m_parentStyleSheet)
            protect(m_parentStyleSheet)->startLoadingDynamicSheet();
        m_loading = true;
        protect(m_cachedSheet)->addClient(protect(m_styleSheetClient));
    } else if (m_parentStyleSheet) {
        m_parentStyleSheet->setLoadErrorOccured();
        protect(m_parentStyleSheet)->checkLoaded();
    }
}

} // namespace WebCore
