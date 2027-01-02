/*
 * Copyright (c) 2008 Google Inc. All rights reserved.
 * Copyright (c) 2023-2025 Apple Inc. All rights reserved.
 * 
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 * 
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 * 
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "CachedResourceHandle.h"
#include "CachedScript.h"
#include "CachedScriptFetcher.h"
#include "CachedScriptSourceProvider.h"
#include "ScriptBufferSourceProvider.h"
#include <JavaScriptCore/SourceCode.h>
#include <JavaScriptCore/SourceProvider.h>
#include <wtf/RefPtr.h>
#include <wtf/URL.h>
#include <wtf/text/TextPosition.h>

namespace WebCore {

// Only the provider is given startPosition; a JSC::SourceCode derives its own from the provider.
class ScriptSourceCode {
public:
    ScriptSourceCode(const String& source, JSC::SourceTaintedness sourceTaintedOrigin, URL&& url = URL(), const TextPosition& startPosition = TextPosition(), JSC::SourceProviderSourceType sourceType = JSC::SourceProviderSourceType::Program)
        : m_provider(JSC::StringSourceProvider::create(source.impl(), JSC::SourceOrigin { url }, url.string(), sourceTaintedOrigin, startPosition, sourceType))
        , m_code(m_provider.copyRef())
    {
    }

    ScriptSourceCode(const ScriptBuffer& source, URL&& url = URL(), URL&& preRedirectURL = URL(), const TextPosition& startPosition = TextPosition(), JSC::SourceProviderSourceType sourceType = JSC::SourceProviderSourceType::Program)
        : m_provider(ScriptBufferSourceProvider::create(source, JSC::SourceOrigin { url }, String { url.string() }, WTF::move(preRedirectURL).string(), startPosition, sourceType))
        , m_code(m_provider.copyRef())
    {
    }

    ScriptSourceCode(CachedScript* cachedScript, JSC::SourceProviderSourceType sourceType, Ref<CachedScriptFetcher>&& scriptFetcher)
        : m_provider(CachedScriptSourceProvider::create(cachedScript, sourceType, WTF::move(scriptFetcher)))
        , m_code(m_provider.copyRef())
        , m_cachedScript(cachedScript)
    {
    }

    ScriptSourceCode(const String& source, JSC::SourceTaintedness sourceTaintedOrigin, URL&& url, const TextPosition& startPosition, JSC::SourceProviderSourceType sourceType, Ref<JSC::ScriptFetcher>&& scriptFetcher, const URL& baseURL = URL())
        : m_provider(JSC::StringSourceProvider::create(source.impl(), JSC::SourceOrigin { url, WTF::move(scriptFetcher), baseURL }, url.string(), sourceTaintedOrigin, startPosition, sourceType))
        , m_code(m_provider.copyRef())
    {
    }

    ScriptSourceCode(const ScriptBuffer& source, URL&& url, URL&& preRedirectURL, const TextPosition& startPosition, JSC::SourceProviderSourceType sourceType, Ref<JSC::ScriptFetcher>&& scriptFetcher)
        : m_provider(ScriptBufferSourceProvider::create(source, JSC::SourceOrigin { url, WTF::move(scriptFetcher) }, String { url.string() }, WTF::move(preRedirectURL).string(), startPosition, sourceType))
        , m_code(m_provider.copyRef())
    {
    }

    bool isEmpty() const { return m_code.length() == 0; }

    const JSC::SourceCode& jsSourceCode() const LIFETIME_BOUND { return m_code; }

    JSC::SourceProvider& provider() const LIFETIME_BOUND { return m_provider.get(); }
    StringView source() const { return m_provider->source(); }

    // Read on every script evaluation, so these go to the provider directly: deriving from m_code
    // would build the line-start table on that path.
    int startLine() const { return m_provider->startPosition().m_line.oneBasedInt(); }
    int startColumn() const { return m_provider->startPosition().m_column.oneBasedInt(); }

    CachedScript* cachedScript() const LIFETIME_BOUND { return m_cachedScript.get(); }

    const URL& url() const LIFETIME_BOUND { return m_provider->sourceOrigin().url(); }
    
private:
    const Ref<JSC::SourceProvider> m_provider;
    JSC::SourceCode m_code;
    CachedResourceHandle<CachedScript> m_cachedScript;
};

} // namespace WebCore
