/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2007-2008 Torch Mobile, Inc.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/FontCache.h>
#include <WebCore/FontCascadeEnums.h>
#include <WebCore/FontCascadeFonts.h>
#include <WebCore/FontDescriptionKey.h>
#include <WebCore/StyleFontKerning.h>
#include <WebCore/StyleFontSynthesisSmallCaps.h>
#include <WebCore/StyleFontVariantCaps.h>
#include <WebCore/StyleFontVariantEmoji.h>
#include <WebCore/StyleTextRendering.h>
#include <array>
#include <wtf/CheckedRef.h>
#include <wtf/HashMap.h>
#include <wtf/PointerComparison.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

class CSSFontSelector;

struct FontCascadeCacheKey {
    struct Family {
        FontFamilyName name;
        Style::FontFamilyKind kind;

        bool operator==(const Family&) const = default;
    };

    FontDescriptionKey fontDescriptionKey; // Shared with the lower level FontCache (caching Font objects)
    Vector<Family, 3> families;
    unsigned fontSelectorId { 0 };
    unsigned fontSelectorVersion { 0 };
    bool hasComplexFontSelector { true };
    Style::FontKerning kerning { Style::FontKerning::Auto };
    Style::TextRendering textRenderingMode { Style::TextRendering::Auto };
    Style::TextSpacingTrim textSpacingTrim { CSS::Keyword::SpaceAll { } };
    UScriptCode script { USCRIPT_COMMON };
    NonCJKGlyphOrientation nonCJKGlyphOrientation { NonCJKGlyphOrientation::Mixed };
    Style::FontSynthesisSmallCaps fontSynthesisSmallCaps { Style::FontSynthesisSmallCaps::Auto };
    Style::FontVariantEmoji variantEmoji { Style::FontVariantEmoji::Normal };
    Style::FontVariantCaps variantCaps { Style::FontVariantCaps::Normal };
    Style::FontVariantAlternates variantAlternates { CSS::Keyword::Normal { } };
    Style::FontPalette fontPalette { CSS::Keyword::Normal { } };
    Style::FontSizeAdjust fontSizeAdjust { CSS::Keyword::None { } };
    bool hasFontVariantOrFeatureSettings { false };

    friend bool operator==(const FontCascadeCacheKey&, const FontCascadeCacheKey&) = default;
};

inline void add(Hasher& hasher, const FontCascadeCacheKey::Family& family)
{
    add(hasher, family.name, family.kind);
}

inline void add(Hasher& hasher, const FontCascadeCacheKey& key)
{
    add(hasher, key.fontDescriptionKey, key.families, key.fontSelectorId, key.fontSelectorVersion, key.kerning, key.textRenderingMode, key.textSpacingTrim, key.script, key.nonCJKGlyphOrientation, key.fontSynthesisSmallCaps, key.variantEmoji, key.variantCaps, key.variantAlternates, key.fontPalette, key.fontSizeAdjust, key.hasFontVariantOrFeatureSettings);
}

FontCascadeCacheKey makeFontCascadeCacheKey(const FontCascadeDescription&, const FontDescription&, CSSFontSelector*);

struct FontCascadeCacheEntry {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(FontCascadeCacheEntry);

    FontCascadeCacheKey key;
    Ref<FontCascadeFonts> fonts;
};

struct FontCascadeCacheKeyHashTraits : HashTraits<FontCascadeCacheKey> {
    static FontCascadeCacheKey emptyValue() { return { }; }
    static void constructDeletedValue(FontCascadeCacheKey& slot) { new (NotNull, &slot.fontDescriptionKey) FontDescriptionKey(WTF::HashTableDeletedValue); }
    static bool isDeletedValue(const FontCascadeCacheKey& key) { return key.fontDescriptionKey.isHashTableDeletedValue(); }
};

class FontCascadeCache final : public FontCacheObserver, public CanMakeCheckedPtr<FontCascadeCache> {
    WTF_MAKE_TZONE_ALLOCATED(FontCascadeCache);
    WTF_MAKE_NONCOPYABLE(FontCascadeCache);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(FontCascadeCache);
public:
    OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(CanMakeCheckedPtr);

    FontCascadeCache();
    ~FontCascadeCache();

    static FontCascadeCache& forCurrentThread();
    static FontCascadeCache* forCurrentThreadIfNotDestroyed();

    void addFontSelector(CSSFontSelector&);
    void removeFontSelector(CSSFontSelector&);

    void invalidate();
    void clearMeasurementCaches();
    void clearShapedTextCaches();
    void pruneUnreferencedEntries();
    void pruneSystemFallbackFonts();
    Ref<FontCascadeFonts> retrieveOrAddCachedFonts(const FontCascadeDescription&, CSSFontSelector*);

private:
    void willInvalidateFontCache() final;
    void fontCacheInvalidated() final;
    void willPurgeInactiveFontData() final;
    void releaseNoncriticalMemory() final;
    void releaseCriticalMemory() final;

    HashMap<FontCascadeCacheKey, std::unique_ptr<FontCascadeCacheEntry>, DefaultHash<FontCascadeCacheKey>, FontCascadeCacheKeyHashTraits> m_entries;
    WeakHashSet<CSSFontSelector> m_fontSelectors;
    const CheckedRef<FontCache> m_fontCache;
};

} // namespace WebCore
