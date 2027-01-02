/*
 * Copyright (C) 2024 Igalia, S.L. All rights reserved.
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
#include "WebExtensionLocalizationUIProcess.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include "Logging.h"
#include "WebExtension.h"
#include <wtf/Language.h>
#include <wtf/text/StringBuilder.h>

namespace WebKit {

static RefPtr<JSON::Object> localizationJSONForWebExtension(WebExtension& webExtension, StringImpl* locale)
{
    StringBuilder pathBuilder;
    pathBuilder.append("_locales/"_s);
    pathBuilder.append(locale);
    pathBuilder.append("/messages.json"_s);

    auto path = pathBuilder.toString();

    auto jsonStringResult = webExtension.resourceStringForPath(path, WebExtension::CacheResult::No, WebExtension::SuppressNotFoundErrors::Yes);
    if (!jsonStringResult) {
        webExtension.recordErrorIfNeeded(jsonStringResult.error());
        return nullptr;
    }

    RefPtr json = JSON::Value::parseJSON(jsonStringResult.value());
    return json ? json->asObject() : nullptr;
}

Ref<WebExtensionLocalization> makeWebExtensionLocalization(WebExtension& webExtension)
{
    RefPtr defaultLocaleString = webExtension.defaultLocale();
    if (isEmpty(defaultLocaleString)) {
        RELEASE_LOG_DEBUG(Extensions, "No default locale provided");
        return WebExtensionLocalization::create(nullptr, nullptr, nullptr, StringImpl::emptySingleton(), StringImpl::emptySingleton());
    }

    RefPtr defaultLocaleJSON = localizationJSONForWebExtension(webExtension, defaultLocaleString);
    if (!defaultLocaleJSON) {
        RELEASE_LOG_DEBUG(Extensions, "No localization found for default locale %s", defaultLocaleString);
        return WebExtensionLocalization::create(nullptr, nullptr, nullptr, StringImpl::emptySingleton(), StringImpl::emptySingleton());
    }

    RELEASE_LOG_DEBUG(Extensions, "Loaded default locale %s", defaultLocaleString);

    auto bestLocaleString = webExtension.bestMatchLocale();
    auto bestLocaleComponents = parseLocale(bestLocaleString);
    RefPtr bestLocaleLanguageOnlyString = WTF::move(bestLocaleComponents.languageCode);

    RELEASE_LOG_DEBUG(Extensions, "Best locale is %s", bestLocaleString);

    RefPtr<JSON::Object> languageJSON;
    if (!isEmpty(bestLocaleLanguageOnlyString) && !equal(bestLocaleLanguageOnlyString, defaultLocaleString)) {
        languageJSON = localizationJSONForWebExtension(webExtension, bestLocaleLanguageOnlyString);
        if (languageJSON)
            RELEASE_LOG_DEBUG(Extensions, "Loaded language-only locale %s", bestLocaleLanguageOnlyString);
    }

    RefPtr<JSON::Object> regionalJSON;
    if (!equal(bestLocaleString, bestLocaleLanguageOnlyString) && !equal(bestLocaleString, defaultLocaleString)) {
        regionalJSON = localizationJSONForWebExtension(webExtension, bestLocaleString);
        if (regionalJSON)
            RELEASE_LOG_DEBUG(Extensions, "Loaded regional locale %s", bestLocaleString);
    }

    return WebExtensionLocalization::create(regionalJSON, languageJSON, defaultLocaleJSON, WTF::move(bestLocaleString), nullptr);
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
