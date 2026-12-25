/*
 * Copyright (C) 2008-2026 Apple Inc. All rights reserved.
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

#include "config.h"
#include "CSSSegmentedFontFace.h"

#include "CSSFontFace.h"
#include "Font.h"
#include "FontCache.h"
#include "FontCreationContext.h"
#include "FontDescription.h"
#include "FontPaletteValues.h"
#include "FontSelector.h"

namespace WebCore {
DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(CSSSegmentedFontFace);

CSSSegmentedFontFace::CSSSegmentedFontFace() = default;

CSSSegmentedFontFace::~CSSSegmentedFontFace()
{
    for (Ref face : m_fontFaces)
        face->removeClient(*this);
}

void CSSSegmentedFontFace::appendFontFace(Ref<CSSFontFace>&& fontFaceMoveIn)
{
    Ref fontFace = WTF::move(fontFaceMoveIn);
    m_cache.clear();
    fontFace->addClient(*this);
    m_fontFaces.append(WTF::move(fontFace));
}

void CSSSegmentedFontFace::fontLoaded(CSSFontFace&)
{
    m_cache.clear();
}

class CSSFontAccessor final : public FontAccessor {
public:
    static Ref<CSSFontAccessor> create(CSSFontFace& fontFace, const FontDescription& fontDescription, const FontPaletteValues& fontPaletteValues, const FontFeatureSettings& alternatesFeatures, bool syntheticBold, bool syntheticItalic)
    {
        return adoptRef(*new CSSFontAccessor(fontFace, fontDescription, fontPaletteValues, alternatesFeatures, syntheticBold, syntheticItalic));
    }

    const Font* font(ExternalResourceDownloadPolicy policy) const final
    {
        if (!m_result || (policy == ExternalResourceDownloadPolicy::Allow
            && (m_fontFace->status() == CSSFontFace::Status::Pending || m_fontFace->status() == CSSFontFace::Status::Loading || m_fontFace->status() == CSSFontFace::Status::TimedOut))) {
            const auto result = protect(m_fontFace)->font(m_fontDescription, m_syntheticBold, m_syntheticItalic, policy, m_fontPaletteValues, m_alternatesFeatures);
            if (!m_result)
                m_result = result;
        }
        return m_result.value().get();
    }

    const Font* fontIfRealized() const final
    {
        return m_result ? m_result->get() : nullptr;
    }

private:
    CSSFontAccessor(CSSFontFace& fontFace, const FontDescription& fontDescription, const FontPaletteValues& fontPaletteValues, const FontFeatureSettings& alternatesFeatures, bool syntheticBold, bool syntheticItalic)
        : m_fontFace(fontFace)
        , m_fontDescription(fontDescription)
        , m_fontPaletteValues(fontPaletteValues)
        , m_alternatesFeatures(alternatesFeatures)
        , m_syntheticBold(syntheticBold)
        , m_syntheticItalic(syntheticItalic)
    {
    }

    NODELETE bool isLoading() const final
    {
        return m_result && m_result.value() && m_result.value()->isInterstitial();
    }

    mutable std::optional<RefPtr<Font>> m_result; // Caches nullptr too
    mutable Ref<CSSFontFace> m_fontFace;
    FontDescription m_fontDescription;
    FontPaletteValues m_fontPaletteValues;
    FontFeatureSettings m_alternatesFeatures;
    bool m_syntheticBold;
    bool m_syntheticItalic;
};

static void appendFont(FontRanges& ranges, Ref<FontAccessor>&& fontAccessor, const Vector<CSSFontFace::UnicodeRange>& unicodeRanges)
{
    if (unicodeRanges.isEmpty()) {
        ranges.appendRange({ 0, 0x7FFFFFFF, WTF::move(fontAccessor) });
        return;
    }

    for (auto& range : unicodeRanges)
        ranges.appendRange({ range.from, range.to, fontAccessor.copyRef() });
}

UniqueRef<FontRanges> CSSSegmentedFontFace::fontRanges(const FontDescription& fontDescription, const FontPaletteValues& fontPaletteValues, const FontFeatureSettings& alternatesFeatures)
{
    auto key = std::make_tuple(FontDescriptionKey(fontDescription), fontPaletteValues, alternatesFeatures);

    if (auto entry = m_cache.find(key); entry != m_cache.end())
        return makeUniqueRef<FontRanges>(entry->value.get());

    // Build the result in a local. The loop below calls out to CSSFontFace::font(), which for a local()
    // source completes the load synchronously, notifies clients and can therefore resolve a FontFace
    // `loaded` promise, running author script that re-enters this function. A reference into m_cache's
    // bucket array would dangle the moment such a reentrant insertion rehashed the table.
    UniqueRef ranges = makeUniqueRef<FontRanges>();
    auto desiredRequest = fontDescription.fontSelectionRequest();

    for (Ref face : m_fontFaces) {
        if (face->computeFailureState())
            continue;

        auto selectionCapabilities = face->fontSelectionCapabilities();

        bool syntheticBold = fontDescription.hasAutoFontSynthesisWeight() && !isFontWeightBold(selectionCapabilities.weight.maximum) && isFontWeightBold(desiredRequest.weight);
        bool syntheticItalic = fontDescription.allowsItalicOrObliqueFontSynthesisStyle() && !isItalic(selectionCapabilities.slope.maximum) && isItalic(desiredRequest.slope);

        // Metrics used for layout come from FontRanges::fontForFirstRange(), which assumes that the first font is non-null.
        auto fontAccessor = CSSFontAccessor::create(face, fontDescription, fontPaletteValues, alternatesFeatures, syntheticBold, syntheticItalic);
        if (ranges->isNull() && !fontAccessor->font(ExternalResourceDownloadPolicy::Forbid))
            continue;
        
        appendFont(ranges, WTF::move(fontAccessor), face->ranges());
    }
    
    ranges->shrinkToFit();
    m_cache.add(WTF::move(key), makeUniqueRef<FontRanges>(ranges.get()));
    return ranges;
}

}
