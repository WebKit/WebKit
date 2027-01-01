/*
 * Copyright (C) 2026 Igalia, S.L.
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
#include "NoVarySearch.h"

#include "RFC8941.h"
#include <wtf/Borrow.h>
#include <wtf/URLParser.h>

namespace WebCore {

// https://httpwg.org/http-extensions/draft-ietf-httpbis-no-vary-search.html#name-parse-a-url-variation-confi
std::optional<NoVarySearch> parseNoVarySearch(StringView value)
{
    auto parsedDictionary = RFC8941::parseDictionaryStructuredFieldValue(value);
    if (!parsedDictionary)
        return std::nullopt;
    NoVarySearch noVarySearch;
    if (auto keyOrderValue = parsedDictionary->getOptional("key-order"_s)) {
        auto* bareItem = std::get_if<RFC8941::BareItem>(&keyOrderValue->first);
        auto* booleanValue = std::get_if<bool>(bareItem);
        if (!bareItem || !booleanValue)
            return std::nullopt;
        noVarySearch.varyOnKeyOrder = !(*booleanValue);
    }

    auto applyInnerList = [](auto& innerList, auto& hashSet) {
        for (auto& itemAndParameters : borrow(innerList)) {
            auto& item = itemAndParameters.first;
            auto* token = std::get_if<String>(&item);
            if (!token)
                return false;
            auto decodeValue = WTF::URLParser::formURLDecode(*token);
            hashSet.append(decodeValue.value_or((*token).impl()));
        }
        return true;
    };

    auto paramsValue = parsedDictionary->getOptional("params"_s);
    auto exceptValue = parsedDictionary->getOptional("except"_s);
    bool hasExcept = exceptValue && std::get_if<RFC8941::InnerList>(&exceptValue->first);
    RFC8941::InnerList* paramsInnerList = paramsValue ? std::get_if<RFC8941::InnerList>(&paramsValue->first) : nullptr;
    auto* paramBareItem = paramsValue ? std::get_if<RFC8941::BareItem>(&paramsValue->first) : nullptr;
    auto* paramBooleanValue = paramBareItem ? std::get_if<bool>(paramBareItem) : nullptr;
    if (paramBooleanValue && *paramBooleanValue) {
        if (hasExcept) {
            if (!applyInnerList(*std::get_if<RFC8941::InnerList>(&exceptValue->first), noVarySearch.params))
                return std::nullopt;
            noVarySearch.paramsType = NoVarySearch::ParamsType::AllowList;
        } else
            noVarySearch.paramsType = NoVarySearch::ParamsType::IgnoreAll;
    } else if (paramsInnerList) {
        if (hasExcept)
            return std::nullopt;
        if (!applyInnerList(*paramsInnerList, noVarySearch.params))
            return std::nullopt;
        noVarySearch.paramsType = NoVarySearch::ParamsType::BlockList;
    } else if (exceptValue || paramBareItem)
        return std::nullopt;

    return noVarySearch;
}

// https://httpwg.org/http-extensions/draft-ietf-httpbis-no-vary-search.html#name-comparing
bool areEquivalentURLs(const NoVarySearch& noVarySearch, const URL& a, const URL& b)
{
    if (!protocolHostAndPortAreEqual(a, b) || a.path() != b.path())
        return false;
    if (noVarySearch.paramsType == NoVarySearch::ParamsType::Default && noVarySearch.varyOnKeyOrder)
        return a == b;
    auto searchParamsA = queryParameters(a);
    auto searchParamsB = queryParameters(b);

    auto filterParams = [](const NoVarySearch& noVarySearch, auto& searchParams) {
        switch (noVarySearch.paramsType) {
        case NoVarySearch::ParamsType::IgnoreAll:
            searchParams.clear();
            break;
        case NoVarySearch::ParamsType::BlockList:
            searchParams.removeAllMatching([noVarySearch](auto& pair) {
                return noVarySearch.params.contains(pair.key.leakRef());
            });
            break;
        case NoVarySearch::ParamsType::AllowList:
            searchParams.removeAllMatching([noVarySearch](auto& pair) {
                return !noVarySearch.params.contains(pair.key.leakRef());
            });
            break;
        case NoVarySearch::ParamsType::Default:
            break;
        }
    };
    filterParams(noVarySearch, searchParamsA);
    filterParams(noVarySearch, searchParamsB);

    if (!noVarySearch.varyOnKeyOrder) {
        std::ranges::stable_sort(searchParamsA, [](auto& x, auto& y) {
            return codePointCompareLessThan(x.key, y.key);
        });
        std::ranges::stable_sort(searchParamsB, [](auto& x, auto& y) {
            return codePointCompareLessThan(x.key, y.key);
        });
    }

    return contentEquals(searchParamsA, searchParamsB);
}

} // namespace WebCore
