/*
 * Copyright (C) 2021 Metrological Group B.V.
 * Copyright (C) 2021 Igalia S.L.
 * Copyright (C) 2021 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "CachedFont.h"
#include "CachedFontClient.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <WebCore/CachedResourceHandle.h>
#include <WebCore/FontLoadRequest.h>
#include <WebCore/FontSelectionAlgorithm.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCWeak.h>
#include <WebCore/ScriptExecutionContext.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

class FontCreationContext;

class CachedFontLoadRequest final : public FontLoadRequest, public CachedFontClient, public RefCounted<CachedFontLoadRequest> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(CachedFontLoadRequest, Loader);
public:
    static Ref<CachedFontLoadRequest> create(CachedFont& font, ScriptExecutionContext& context)
    {
        return adoptRef(*new CachedFontLoadRequest(font, context));
    }

    ~CachedFontLoadRequest()
    {
        if (!m_fontLoadRequestClient)
            return;
        // CachedResource::removeClient() must not run during GC sweep. Our entry in the resource's
        // weak client set goes away with us, so only the last-client bookkeeping needs deferring.
        if (isInGCDestructor()) [[unlikely]] {
            CachedResource::removeClientsDestroyedByGCAfterSweep(m_font.get());
            return;
        }
        protect(m_font)->removeClient(*this);
    }

    // CachedResourceClient.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    CachedFont& cachedFont() const LIFETIME_BOUND { return *m_font; }

private:
    CachedFontLoadRequest(CachedFont& font, ScriptExecutionContext& context)
        : m_font(&font)
        , m_context(context)
    {
    }

    URL url() const final { return protect(m_font)->url(); }
    bool isPending() const final { return m_font->status() == CachedResource::Status::Pending; }
    bool isLoading() const final { return m_font->isLoading(); }
    bool errorOccurred() const final { return m_font->errorOccurred(); }

    bool ensureCustomFontData() final
    {
        RefPtr font = m_font;
        bool result = font->ensureCustomFontData();
        if (!result && font->didRefuseToParseCustomFontWithSafeFontParser()) {
            if (RefPtr context = m_context.get()) {
                auto message = makeString("[Lockdown Mode] This font wasn't parsed: "_s, protect(font->url().string()));
                context->addConsoleMessage(MessageSource::Security, MessageLevel::Info, message);
            }
        }
        return result;
    }

    RefPtr<Font> createFont(const FontDescription& description, const FontCreationContext& fontCreationContext) final
    {
        return protect(m_font)->createFont(description, fontCreationContext);
    }

    void setClient(FontLoadRequestClient* client) final
    {
        WeakPtr oldClient = std::exchange(m_fontLoadRequestClient, client);
        if (!client && oldClient) {
            // A GC destructor (e.g. a CSSFontFaceSource released while sweeping its owner) may clear
            // the client. CachedResource::removeClient() must not run during GC sweep, so defer it.
            if (isInGCDestructor()) [[unlikely]] {
                deferUntilAfterSweep([protectedThis = Ref { *this }] {
                    if (!protectedThis->m_fontLoadRequestClient)
                        protect(protectedThis->m_font)->removeClient(protectedThis.get());
                });
                return;
            }
            protect(m_font)->removeClient(*this);
        } else if (client && !oldClient)
            protect(m_font)->addClient(*this);
    }

    bool isCachedFontLoadRequest() const final { return true; }

    void fontLoaded(CachedFont& font) final
    {
        if (m_fontLoadedProcessed)
            return;

        m_fontLoadedProcessed = true;
        ASSERT_UNUSED(font, &font == m_font.get());
        if (RefPtr client = m_fontLoadRequestClient.get())
            client->fontLoaded(*this); // fontLoaded() might destroy this object. Don't deref its members after it.
    }

    CachedResourceHandle<CachedFont> m_font;
    WeakPtr<FontLoadRequestClient> m_fontLoadRequestClient;
    GCWeak<ScriptExecutionContext> m_context;
    bool m_fontLoadedProcessed { false };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_FONTLOADREQUEST(WebCore::CachedFontLoadRequest, isCachedFontLoadRequest())
