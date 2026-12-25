/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */


#include "config.h"
#include "ImageRenditionOptions.h"

#include "Document.h"
#include "DocumentPage.h"
#include "Page.h"
#include "StyleComputedStyle.h"

namespace WebCore {

static ImageRenditionOptions optionsWithDocumentAppearanceAndSettings(const Document& document)
{
    ImageRenditionOptions options;
    if (RefPtr page = document.page()) {
        options.useDarkAppearance = page->useDarkAppearance() ? UseDarkAppearance::Yes : UseDarkAppearance::No;
        options.useElevatedUserInterfaceLevel = page->useElevatedUserInterfaceLevel() ? UseElevatedUserInterfaceLevel::Yes : UseElevatedUserInterfaceLevel::No;
    }
    options.contentSettings = ImageContentSettings { document.settings() };
    return options;
}

ImageRenditionOptions ImageRenditionOptions::forDocument(const Document& document, URL url, std::span<const CSS::ParamFunction> urlLinkParameters)
{
    auto options = optionsWithDocumentAppearanceAndSettings(document);
    options.setParsedURL({ WTF::move(url), document.cssParserContext() }, urlLinkParameters);
    return options;
}

static UseDarkAppearance resolveUseDarkAppearance(const Document& document, [[maybe_unused]] const Style::ComputedStyle* style)
{
#if ENABLE(DARK_MODE_CSS)
    // When the element or the document (via <meta name="color-scheme">) has a used color-scheme, SVG images follow it. Otherwise keep following the page appearance.
    if (!document.resolvedColorScheme(style).isEmpty())
        return document.useDarkAppearance(style) ? UseDarkAppearance::Yes : UseDarkAppearance::No;
#endif
    RefPtr page = document.page();
    return page && page->useDarkAppearance() ? UseDarkAppearance::Yes : UseDarkAppearance::No;
}

ImageRenditionOptions ImageRenditionOptions::forStyle(const Document& document, const Style::ComputedStyle* style, URL url, std::span<const CSS::ParamFunction> urlLinkParameters)
{
    return forStyle(document, style, ParsedImageURL { WTF::move(url), document.cssParserContext() }, urlLinkParameters);
}

ImageRenditionOptions ImageRenditionOptions::forStyle(const Document& document, const Style::ComputedStyle* style, ParsedImageURL parsedURL, std::span<const CSS::ParamFunction> urlLinkParameters)
{
    auto options = optionsWithDocumentAppearanceAndSettings(document);
    options.useDarkAppearance = resolveUseDarkAppearance(document, style);
    if (style)
        options.setParsedURL(WTF::move(parsedURL), urlLinkParameters, style->linkParametersOutOfLine());
    else
        options.setParsedURL(WTF::move(parsedURL), urlLinkParameters);
    return options;
}

ImageRenditionOptions ImageRenditionOptions::forParserContext(const CSSParserContext& context, URL url, std::span<const CSS::ParamFunction> urlLinkParameters)
{
    ImageRenditionOptions options;
    options.setParsedURL({ WTF::move(url), context }, urlLinkParameters);
    return options;
}

void ImageRenditionOptions::setParsedURL(ParsedImageURL url, std::span<const CSS::ParamFunction> urlLinkParameters, const Style::LinkParameters& linkParametersProperty)
{
    Vector<CSS::ParamFunction> parameters { url.linkParameters() };
    parameters.append(urlLinkParameters);
    parsedURL = WTF::move(url);
    linkParameters = Style::linkParametersForResource(linkParametersProperty, parameters);
}

} // namespace WebCore
