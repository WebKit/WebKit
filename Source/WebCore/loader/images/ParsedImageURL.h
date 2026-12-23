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

#pragma once

#include <WebCore/CSSLinkParameter.h>
#include <span>
#include <wtf/RefPtr.h>
#include <wtf/URL.h>

namespace WebCore {

class SVGFragmentIdentifierCandidates;
struct CSSParserContext;

class ParsedImageURL {
public:
    WEBCORE_EXPORT ParsedImageURL();
    ParsedImageURL(URL, const CSSParserContext&);
    WEBCORE_EXPORT ParsedImageURL(const ParsedImageURL&);
    WEBCORE_EXPORT ParsedImageURL(ParsedImageURL&&);
    WEBCORE_EXPORT ~ParsedImageURL();

    WEBCORE_EXPORT ParsedImageURL& operator=(const ParsedImageURL&);
    WEBCORE_EXPORT ParsedImageURL& operator=(ParsedImageURL&&);

    // Doesn't include the fragment directive.
    const URL& url() const LIFETIME_BOUND { return m_url; }

    const SVGFragmentIdentifierCandidates* svgFragmentIdentifierCandidates() const LIFETIME_BOUND;
    std::span<const CSS::ParamFunction> linkParameters() const LIFETIME_BOUND;

    bool operator==(const ParsedImageURL& other) const { return m_url == other.m_url; }

private:
    struct Data;

    URL m_url;
    RefPtr<const Data> m_data;
};

} // namespace WebCore
