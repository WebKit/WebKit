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
#include "ParsedImageURL.h"

#include "CSSPropertyParserConsumer+LinkParameters.h"
#include "SVGFragmentIdentifierCandidates.h"
#include <wtf/FixedVector.h>
#include <wtf/RefCounted.h>

namespace WebCore {

struct ParsedImageURL::Data : RefCounted<Data> {
    Data(const URL&, FixedVector<CSS::ParamFunction>&&);

    const std::optional<SVGFragmentIdentifierCandidates> svgFragmentIdentifierCandidates;
    const FixedVector<CSS::ParamFunction> linkParameters;
};

static std::optional<SVGFragmentIdentifierCandidates> parseSVGFragmentIdentifierCandidates(const URL& url)
{
    if (!url.hasFragmentIdentifier())
        return std::nullopt;
    return std::optional<SVGFragmentIdentifierCandidates> { std::in_place, url.fragmentIdentifier() };
}

ParsedImageURL::Data::Data(const URL& url, FixedVector<CSS::ParamFunction>&& linkParameters)
    : svgFragmentIdentifierCandidates(parseSVGFragmentIdentifierCandidates(url))
    , linkParameters(WTF::move(linkParameters))
{
}

ParsedImageURL::ParsedImageURL() = default;
ParsedImageURL::ParsedImageURL(const ParsedImageURL&) = default;
ParsedImageURL::ParsedImageURL(ParsedImageURL&&) = default;
ParsedImageURL::~ParsedImageURL() = default;
ParsedImageURL& ParsedImageURL::operator=(const ParsedImageURL&) = default;
ParsedImageURL& ParsedImageURL::operator=(ParsedImageURL&&) = default;

ParsedImageURL::ParsedImageURL(URL url, const CSSParserContext& context)
    : m_url(WTF::move(url))
{
    FixedVector<CSS::ParamFunction> linkParameters { CSSPropertyParserHelpers::parseLinkParametersFromFragmentDirective(m_url.consumeFragmentDirective(), context) };

    if (m_url.hasFragmentIdentifier() || !linkParameters.isEmpty())
        m_data = adoptRef(*new Data(m_url, WTF::move(linkParameters)));
}

const SVGFragmentIdentifierCandidates* ParsedImageURL::svgFragmentIdentifierCandidates() const
{
    return m_data && m_data->svgFragmentIdentifierCandidates ? &*m_data->svgFragmentIdentifierCandidates : nullptr;
}

std::span<const CSS::ParamFunction> ParsedImageURL::linkParameters() const
{
    return m_data ? m_data->linkParameters.span() : std::span<const CSS::ParamFunction> { };
}

} // namespace WebCore
