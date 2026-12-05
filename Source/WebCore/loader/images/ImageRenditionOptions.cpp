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

#include "CSSPropertyParserConsumer+LinkParameters.h"
#include "DocumentPage.h"

namespace WebCore {

ImageRenditionOptions ImageRenditionOptions::forDocument(const Document& document, ImageRenditionOptions options)
{
    if (RefPtr page = document.page()) {
        options.useDarkAppearance = page->useDarkAppearance() ? UseDarkAppearance::Yes : UseDarkAppearance::No;
        options.useElevatedUserInterfaceLevel = page->useElevatedUserInterfaceLevel() ? UseElevatedUserInterfaceLevel::Yes : UseElevatedUserInterfaceLevel::No;
    }
    options.contentSettings = ImageContentSettings { document.settings() };
    return options;
}

void ImageRenditionOptions::setImageURL(const Document& document, URL url, std::span<const CSS::ParamFunction> urlLinkParameters, const Style::LinkParameters& linkParametersProperty)
{
    setImageURL(document.cssParserContext(), WTF::move(url), urlLinkParameters, linkParametersProperty);
}

void ImageRenditionOptions::setImageURL(const CSSParserContext& context, URL url, std::span<const CSS::ParamFunction> urlLinkParameters, const Style::LinkParameters& linkParametersProperty)
{
    auto fragmentDirective = url.consumeFragmentDirective();
    auto parameters = CSSPropertyParserHelpers::parseLinkParametersFromFragmentDirective(fragmentDirective, context);
    parameters.append(urlLinkParameters);
    fragmentURL = WTF::move(url);
    linkParameters = Style::linkParametersForResource(linkParametersProperty, parameters);
}

} // namespace WebCore
