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
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH
 * DAMAGE.
 */

#include "config.h"
#include "NetworkInterception.h"

#include <wtf/MainThread.h>
#include <wtf/StdLibExtras.h>

namespace Inspector {

const ContentSearchUtilities::Searcher& InspectorURLPattern::searcher() const
{
    ASSERT(isMainThread());
    if (!compiledSearcher) {
        auto searchType = isRegex ? ContentSearchUtilities::SearchType::Regex : ContentSearchUtilities::SearchType::ExactString;
        auto searchCaseSensitive = caseSensitive ? ContentSearchUtilities::SearchCaseSensitive::Yes : ContentSearchUtilities::SearchCaseSensitive::No;
        compiledSearcher = ContentSearchUtilities::createSearcherForString(url.impl(), searchType, searchCaseSensitive);
    }
    return *compiledSearcher;
}

bool InspectorURLPattern::matches(const URL& requestURL) const
{
    URL urlWithoutFragment = requestURL;
    urlWithoutFragment.removeFragmentIdentifier();
    const String& urlString = urlWithoutFragment.string();
    if (urlString.isEmpty())
        return false;

    if (url.isEmpty())
        return true;

    return ContentSearchUtilities::searcherMatchesText(searcher(), urlString.impl());
}

bool InterceptPattern::matches(const URL& url) const
{
    return WTF::switchOn(urlPattern, [&](const auto& pattern) {
        return pattern.matches(url);
    });
}

bool NetworkInterception::isConfiguredForURL(const URL& url) const
{
    return patterns.containsIf([&](auto& pattern) {
        return pattern.matches(url);
    });
}

bool NetworkInterception::matches(const URL& url, NetworkInterceptionPhase phase, NetworkInterceptOwner owner) const
{
    return patterns.containsIf([&](auto& pattern) {
        return pattern.owner == owner && pattern.phase == phase && pattern.matches(url);
    });
}

} // namespace Inspector
