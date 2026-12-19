/*
    Copyright (C) 1998 Lars Knoll (knoll@mpi-hd.mpg.de)
    Copyright (C) 2001 Dirk Mueller (mueller@kde.org)
    Copyright (C) 2002 Waldo Bastian (bastian@kde.org)
    Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
    Copyright (C) 2004-2017 Apple Inc. All rights reserved.

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Library General Public
    License as published by the Free Software Foundation; either
    version 2 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Library General Public License for more details.

    You should have received a copy of the GNU Library General Public License
    along with this library; see the file COPYING.LIB.  If not, write to
    the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
    Boston, MA 02110-1301, USA.
*/

#include "config.h"
#include "CachedCSSStyleSheet.h"

#include "CSSStyleSheet.h"
#include "CachedResourceClientWalker.h"
#include "CachedResourceRequest.h"
#include "CachedStyleSheetClient.h"
#include "CommonAtomStrings.h"
#include "HTTPHeaderNames.h"
#include "HTTPParsers.h"
#include "MIMEType.h"
#include "MemoryCache.h"
#include "SharedBuffer.h"
#include "StyleSheetContents.h"
#include "TextResourceDecoder.h"

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore {

CachedCSSStyleSheet::CachedCSSStyleSheet(CachedResourceRequest&& request, PAL::SessionID sessionID, const CookieJar* cookieJar)
    : CachedResource(WTF::move(request), Type::CSSStyleSheet, sessionID, cookieJar)
    , m_decoder(TextResourceDecoder::create(TextResourceDecoder::ContentType::CSS, request.charset()))
{
}

CachedCSSStyleSheet::~CachedCSSStyleSheet()
{
    if (auto* parsedStyleSheetCache = m_parsedStyleSheetCache.get())
        parsedStyleSheetCache->removedFromMemoryCache();
}

void CachedCSSStyleSheet::didAddClient(CachedResourceClient& client)
{
    Ref protectedClient = client;

    ASSERT(protectedClient->resourceClientType() == CachedStyleSheetClient::expectedType());
    // CachedResource::didAddClient() must be before setCSSStyleSheet(),
    // because setCSSStyleSheet() may cause scripts to be executed, which could destroy the client if it is an instance of HTMLLinkElement.
    // see the comment of HTMLLinkElement::setCSSStyleSheet.
    CachedResource::didAddClient(protectedClient);

    // didAddClient calls client.notifyFinished, and the client might have removed itself, so check if it's still a client.
    if (!isLoading() && hasClient(protectedClient))
        downcast<CachedStyleSheetClient>(protectedClient).setCSSStyleSheet(m_resourceRequest.url().string(), response().url(), m_decoder->encoding().name(), *this);
}

void CachedCSSStyleSheet::setEncoding(const String& chs)
{
    protect(m_decoder)->setEncoding(chs, TextResourceDecoder::EncodingSource::HTTPHeader);
}

ASCIILiteral CachedCSSStyleSheet::encoding() const
{
    return m_decoder->encoding().name();
}

std::expected<String, CachedCSSStyleSheet::Error> CachedCSSStyleSheet::sheetText(MIMETypeCheckHint mimeTypeCheckHint, ForceUTF8Encoding forceUTF8Encoding) const
{
    // Ensure hasValidMIMEType and hasHTTPStatusOK always get set (even if m_data is null or empty) — which in turn
    // ensures that if the MIME type isn't text/css or the HTTP status isn't an OK status, we never load the resource.
    // https://html.spec.whatwg.org/#link-type-stylesheet:process-the-linked-resource
    if (auto err = canUseSheet(mimeTypeCheckHint))
        return std::unexpected(*err);

    RefPtr data = resourceBuffer();
    if (!data || data->isEmpty())
        return String();

    switch (forceUTF8Encoding) {
    case ForceUTF8Encoding::No:
        if (!m_decodedSheetText.isNull())
            return m_decodedSheetText;

        // Don't cache the decoded text, regenerating is cheap and it can use quite a bit of memory.
        return protect(m_decoder)->decodeAndFlush(data->makeContiguous()->span());

    case ForceUTF8Encoding::Yes:
        return TextResourceDecoder::textFromUTF8(data->makeContiguous()->span());
    }
}

void CachedCSSStyleSheet::setBodyDataFrom(const CachedResource& resource)
{
    ASSERT(resource.type() == type());
    const auto& sheet = downcast<const CachedCSSStyleSheet>(resource);

    CachedResource::setBodyDataFrom(sheet);

    m_decoder = sheet.m_decoder;
    m_decodedSheetText = sheet.m_decodedSheetText;
    if (RefPtr parsedStyleSheetCache = sheet.m_parsedStyleSheetCache)
        saveParsedStyleSheet(parsedStyleSheetCache.releaseNonNull());
}

void CachedCSSStyleSheet::finishLoading(const FragmentedSharedBuffer* data, const NetworkLoadMetrics& metrics)
{
    if (data) {
        Ref contiguousData = data->makeContiguous();
        setEncodedSize(data->size());
        // Decode the data to find out the encoding and keep the sheet text around during checkNotify()
        m_decodedSheetText = protect(m_decoder)->decodeAndFlush(contiguousData->span());
        setResourceBuffer(WTF::move(contiguousData));
    } else {
        setResourceBuffer(nullptr);
        setEncodedSize(0);
    }
    setLoading(false);
    checkNotify(metrics);
    // Clear the decoded text as it is unlikely to be needed immediately again and is cheap to regenerate.
    m_decodedSheetText = String();
}

void CachedCSSStyleSheet::checkNotify(const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess)
{
    if (isLoading())
        return;

    CachedResourceClientWalker<CachedStyleSheetClient> walker(*this);
    while (RefPtr client = walker.next())
        client->setCSSStyleSheet(m_resourceRequest.url().string(), response().url(), m_decoder->encoding().name(), *this);
}

String CachedCSSStyleSheet::responseMIMEType() const
{
    return extractMIMETypeFromMediaType(response().httpHeaderField(HTTPHeaderName::ContentType));
}

bool CachedCSSStyleSheet::mimeTypeAllowedByNosniff() const
{
    return parseContentTypeOptionsHeader(response().httpHeaderField(HTTPHeaderName::XContentTypeOptions)) != ContentTypeOptionsDisposition::Nosniff || responseMIMEType() == "text/css"_s;
}

ReferrerPolicy CachedCSSStyleSheet::referrerPolicy() const
{
    return parseReferrerPolicy(response().httpHeaderField(HTTPHeaderName::ReferrerPolicy), ReferrerPolicySource::HTTPHeader).value_or(ReferrerPolicy::EmptyString);
}

std::optional<CachedCSSStyleSheet::Error> CachedCSSStyleSheet::canUseSheet(MIMETypeCheckHint mimeTypeCheckHint) const
{
    if (errorOccurred())
        return CachedCSSStyleSheet::Error::UnsuccessfulRequest;

    // https://html.spec.whatwg.org/#fetching-and-processing-a-resource-from-a-link-element:processresponseconsumebody
    auto shouldAvoidUsingStyleSheetDueToUnsuccessfulRequest = [&] {
#if PLATFORM(COCOA)
        if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DoNotLoadStyleSheetIfHTTPStatusIsNotOK))
            return false;
#endif
        return response().url().protocolIsInHTTPFamily() && !response().isSuccessful();
    }();

    if (shouldAvoidUsingStyleSheetDueToUnsuccessfulRequest)
        return CachedCSSStyleSheet::Error::UnsuccessfulRequest;

    if (!mimeTypeAllowedByNosniff())
        return CachedCSSStyleSheet::Error::InvalidMIMEType;

    if (mimeTypeCheckHint == MIMETypeCheckHint::Lax)
        return std::nullopt;

    // This check exactly matches Firefox.  Note that we grab the Content-Type
    // header directly because we want to see what the value is BEFORE content
    // sniffing.  Firefox does this by setting a "type hint" on the channel.
    // This implementation should be observationally equivalent.
    //
    // This code defaults to allowing the stylesheet for non-HTTP protocols so
    // folks can use standards mode for local HTML documents.
    String mimeType = responseMIMEType();
    // FIXME: Compare the essence of the parsed MIME type instead.
    bool typeOK = mimeType.isEmpty() || mimeType == "text/css"_s || mimeType == "application/x-unknown-content-type"_s || !MIMEType::parse(mimeType);
    if (!typeOK)
        return Error::InvalidMIMEType;

    return { };
}

void CachedCSSStyleSheet::destroyDecodedData()
{
    if (!m_parsedStyleSheetCache)
        return;

    m_parsedStyleSheetCache->removedFromMemoryCache();
    m_parsedStyleSheetCache = nullptr;

    setDecodedSize(0);
}

RefPtr<StyleSheetContents> CachedCSSStyleSheet::restoreParsedStyleSheet(const CSSParserContext& context, CachePolicy cachePolicy, FrameLoader& loader)
{
    RefPtr parsedStyleSheetCache = m_parsedStyleSheetCache;
    if (!parsedStyleSheetCache)
        return nullptr;
    if (!parsedStyleSheetCache->subresourcesAllowReuse(cachePolicy, loader)) {
        parsedStyleSheetCache->removedFromMemoryCache();
        m_parsedStyleSheetCache = nullptr;
        return nullptr;
    }

    ASSERT(parsedStyleSheetCache->isCacheable());
    ASSERT(parsedStyleSheetCache->isInMemoryCache());

    // Contexts must be identical so we know we would get the same exact result if we parsed again.
    if (parsedStyleSheetCache->parserContext() != context)
        return nullptr;

    didAccessDecodedData(MonotonicTime::now());

    return m_parsedStyleSheetCache;
}

void CachedCSSStyleSheet::saveParsedStyleSheet(Ref<StyleSheetContents>&& sheet)
{
    ASSERT(sheet->isCacheable());

    if (auto* parsedStyleSheetCache = m_parsedStyleSheetCache.get())
        parsedStyleSheetCache->removedFromMemoryCache();
    m_parsedStyleSheetCache = sheet.copyRef();
    sheet->addedToMemoryCache();

    setDecodedSize(sheet->estimatedSizeInBytes());
}

}
