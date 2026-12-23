/*
 * Copyright (C) 2007-2021 Apple Inc. All rights reserved.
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
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "FontLoadRequest.h"
#include "TrustedFonts.h"
#include <JavaScriptCore/ArrayBufferView.h>
#include <WebCore/GCWeak.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

class CSSFontFace;
class CSSFontSelector;
class SharedBuffer;
class Document;
class Font;
class FontCreationContext;
class FontDescription;
class SVGFontFaceElement;
class WeakPtrImplWithEventTargetData;

struct FontCustomPlatformData;

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(CSSFontFaceSource);
class CSSFontFaceSource final : public FontLoadRequestClient {
    WTF_MAKE_TZONE_ALLOCATED(CSSFontFaceSource);
public:
    CSSFontFaceSource(CSSFontFace& owner, const AtomString& fontFaceName);
    CSSFontFaceSource(CSSFontFace& owner, const AtomString& fontFaceName, SVGFontFaceElement&);
    CSSFontFaceSource(CSSFontFace& owner, CSSFontSelector&, Ref<FontLoadRequest>&&);
    CSSFontFaceSource(CSSFontFace& owner, Ref<JSC::ArrayBufferView>&&);
    virtual ~CSSFontFaceSource();

    // FontLoadRequestClient.
    NODELETE void ref() const final;
    void deref() const final;

    //                      => Success
    //                    //
    // Pending => Loading
    //                    \\.
    //                      => Failure
    enum class Status {
        Pending,
        Loading,
        Success,
        Failure
    };
    Status status() const { return m_status; }

    void opportunisticallyStartFontDataURLLoading(DownloadableBinaryFontTrustedTypes);

    void load(DownloadableBinaryFontTrustedTypes, Document* = nullptr);
    RefPtr<Font> font(const FontDescription&, bool syntheticBold, bool syntheticItalic, const FontCreationContext&);

    FontLoadRequest* fontLoadRequest() const LIFETIME_BOUND { return m_fontRequest.get(); }
    bool requiresExternalResource() const { return m_fontRequest.get(); }

    NODELETE bool isSVGFontFaceSource() const;
    SVGFontFaceElement* svgFontFaceElement() const;

private:
    NODELETE bool shouldIgnoreFontLoadCompletions() const;

    void fontLoaded(FontLoadRequest&) override;

    NODELETE void setStatus(Status);

    CSSFontFace& cssFontFace() const { return m_owningCSSFontFace.get(); }

    RefPtr<FontCustomPlatformData> loadCustomFont(SharedBuffer&, DownloadableBinaryFontTrustedTypes);

    AtomString m_fontFaceName; // Font name for local fonts
    WeakRef<CSSFontFace> m_owningCSSFontFace; // Our owning font face.
    WeakPtr<CSSFontSelector> m_fontSelector; // For remote fonts, to orchestrate loading.
    const RefPtr<FontLoadRequest> m_fontRequest; // Also for remote fonts, a pointer to the resource request.

    const RefPtr<SharedBuffer> m_generatedOTFBuffer;
    const RefPtr<JSC::ArrayBufferView> m_immediateSource;
    RefPtr<FontCustomPlatformData> m_immediateFontCustomPlatformData;

    GCWeak<SVGFontFaceElement, WeakPtrImplWithEventTargetData> m_svgFontFaceElement;
    RefPtr<FontCustomPlatformData> m_inDocumentCustomPlatformData;

    Status m_status { Status::Pending };
    bool m_hasSVGFontFaceElement { false };
};

} // namespace WebCore
