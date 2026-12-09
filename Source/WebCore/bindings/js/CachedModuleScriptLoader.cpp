/*
 * Copyright (C) 2015-2016 Apple Inc. All rights reserved.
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
#include "CachedModuleScriptLoader.h"

#include "CachedCSSStyleSheet.h"
#include "CachedScript.h"
#include "CachedScriptFetcher.h"
#include "DOMWrapperWorld.h"
#include "Document.h"
#include "GCAllocation.h"
#include "JSDOMBinding.h"
#include "JSDOMPromiseDeferred.h"
#include "LocalFrame.h"
#include "ModuleFetchParameters.h"
#include "ResourceLoaderOptions.h"
#include "ScriptController.h"
#include "ScriptModuleLoader.h"
#include "ScriptSourceCode.h"
#include <JavaScriptCore/ImportMap.h>

namespace WebCore {

Ref<CachedModuleScriptLoader> CachedModuleScriptLoader::create(ModuleScriptLoaderClient& client, DeferredPromise& promise, CachedScriptFetcher& scriptFetcher, RefPtr<JSC::ScriptFetchParameters>&& parameters)
{
    return adoptRef(*new CachedModuleScriptLoader(client, promise, scriptFetcher, WTF::move(parameters)));
}

CachedModuleScriptLoader::CachedModuleScriptLoader(ModuleScriptLoaderClient& client, DeferredPromise& promise, CachedScriptFetcher& scriptFetcher, RefPtr<JSC::ScriptFetchParameters>&& parameters)
    : ModuleScriptLoader(client, promise, scriptFetcher, WTF::move(parameters))
{
}

CachedModuleScriptLoader::~CachedModuleScriptLoader()
{
    if (isInGCDestructor()) {
        CachedResource::removeClientsDestroyedByGCAfterSweep(WTF::move(m_cachedResource));
        return;
    }
    if (m_cachedResource) {
        protect(m_cachedResource)->removeClient(*this);
        m_cachedResource = nullptr;
    }
}

bool CachedModuleScriptLoader::load(Document& document, URL&& sourceURL, std::optional<ServiceWorkersMode> serviceWorkersMode, const URL& referrer)
{
    ASSERT(m_promise);
    ASSERT(!m_cachedResource);
    // https://html.spec.whatwg.org/multipage/webappapis.html#fetch-a-single-imported-module-script
    String integrity;
    if (m_parameters)
        integrity = m_parameters->integrity();
    else if (auto* globalObject = document.globalObject())
        integrity = protect(globalObject->importMap())->integrityForURL(sourceURL);
    auto destination = FetchOptionsDestination::Script;
    if (m_parameters) {
        switch (m_parameters->type()) {
        case JSC::ScriptFetchParameters::Type::JSON:
            destination = FetchOptionsDestination::Json;
            break;
        case JSC::ScriptFetchParameters::Type::Text:
            destination = FetchOptionsDestination::Text;
            break;
        case JSC::ScriptFetchParameters::Type::CSS:
            destination = FetchOptionsDestination::Style;
            break;
        default:
            break;
        }
    }

    m_cachedResource = protect(scriptFetcher())->requestModuleResource(document, sourceURL, destination, WTF::move(integrity), serviceWorkersMode, referrer);
    if (!m_cachedResource)
        return false;
    m_sourceURL = WTF::move(sourceURL);

    // If the content is already cached, this immediately calls notifyFinished.
    protect(m_cachedResource)->addClient(*this);
    return true;
}

void CachedModuleScriptLoader::notifyFinished(CachedResource& resource, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess)
{
    notifyFinishedInternal(resource);
}

void CachedModuleScriptLoader::setCSSStyleSheet(const String&, const URL&, ASCIILiteral, const CachedCSSStyleSheet& resource)
{
    notifyFinishedInternal(resource);
}

void CachedModuleScriptLoader::notifyFinishedInternal(const CachedResource& resource)
{
    // m_cachedResource == nullptr means we already got notified, so don't do any work.
    if (!m_cachedResource)
        return;

    ASSERT_UNUSED(resource, &resource == m_cachedResource.get());
    ASSERT(m_promise);

    Ref<CachedModuleScriptLoader> protectedThis(*this);
    if (m_client)
        m_client->notifyFinished(*this, WTF::move(m_sourceURL), m_promise.releaseNonNull());

    // Remove the client after calling notifyFinished to keep the data buffer in
    // CachedResource alive while notifyFinished processes the resource.
    protect(m_cachedResource)->removeClient(*this);
    m_cachedResource = nullptr;
}

}
