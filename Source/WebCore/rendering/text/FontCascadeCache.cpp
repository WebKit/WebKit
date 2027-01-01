/*
 * Copyright (C) 2006-2021 Apple Inc. All rights reserved.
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

#include "config.h"
#include "FontCascadeCache.h"

#include "CSSFontSelector.h"
#include "FontCache.h"
#include "FontCascadeDescription.h"
#include "ThreadGlobalData.h"
#include <wtf/Borrow.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(FontCascadeCache);

FontCascadeCache::FontCascadeCache()
    : m_fontCache(FontCache::forCurrentThread())
{
    m_fontCache->addObserver(*this);
}

FontCascadeCache::~FontCascadeCache()
{
    m_fontCache->removeObserver(*this);
}

FontCascadeCache& FontCascadeCache::forCurrentThread()
{
    return threadGlobalDataSingleton().fontCascadeCache();
}

FontCascadeCache* FontCascadeCache::forCurrentThreadIfNotDestroyed()
{
    return threadGlobalDataSingleton().fontCascadeCacheIfNotDestroyed();
}

void FontCascadeCache::addFontSelector(CSSFontSelector& fontSelector)
{
    ASSERT(!m_fontSelectors.contains(fontSelector));
    m_fontSelectors.add(fontSelector);
}

void FontCascadeCache::removeFontSelector(CSSFontSelector& fontSelector)
{
    ASSERT(m_fontSelectors.contains(fontSelector));
    m_fontSelectors.remove(fontSelector);
}

void FontCascadeCache::willInvalidateFontCache()
{
    invalidate();
}

void FontCascadeCache::fontCacheInvalidated()
{
    for (Ref fontSelector : copyToVectorOf<Ref<CSSFontSelector>>(m_fontSelectors))
        fontSelector->fontCacheInvalidated();
}

void FontCascadeCache::willPurgeInactiveFontData()
{
    pruneUnreferencedEntries();
    pruneSystemFallbackFonts();
    clearShapedTextCaches();
}

void FontCascadeCache::releaseNoncriticalMemory()
{
    clearMeasurementCaches();
    for (auto& entry : borrow(m_entries).values()) {
        Ref { entry->fonts }->forEachRealizedFont([](const Font& font) {
            font.platformData().releaseNoncriticalMemory();
        });
    }
}

void FontCascadeCache::releaseCriticalMemory()
{
    clearShapedTextCaches();
}

void FontCascadeCache::invalidate()
{
    m_entries.clear();
}

void FontCascadeCache::clearMeasurementCaches()
{
    for (auto& value : borrow(m_entries).values()) {
        value->fonts.get().glyphGeometryCache().clear();
        value->fonts.get().characterAdvancesCache().clear();
    }
}

void FontCascadeCache::clearShapedTextCaches()
{
    for (auto& value : borrow(m_entries).values()) {
        Ref fonts = value->fonts;
        fonts->clearShapedTextCache();
        fonts->characterAdvancesCache().clear();
    }
}

void FontCascadeCache::pruneUnreferencedEntries()
{
    m_entries.removeIf([](auto& entry) {
        return entry.value->fonts.get().hasOneRef();
    });
}

void FontCascadeCache::pruneSystemFallbackFonts()
{
    for (auto& entry : borrow(m_entries).values())
        Ref { entry->fonts }->pruneSystemFallbacks();
}

FontCascadeCacheKey makeFontCascadeCacheKey(const FontCascadeDescription& description, const FontDescription& fontDescription, CSSFontSelector* fontSelector)
{
    unsigned familyCount = description.familyCount();
    auto hasComplexFontSelector = fontSelector && !fontSelector->isSimpleFontSelectorForDescription();
    return FontCascadeCacheKey {
        FontDescriptionKey(fontDescription),
        Vector<FontCascadeCacheKey::Family, 3>(familyCount, [&](size_t familyIndex) {
            auto& family = description.familyAt(familyIndex);
            return FontCascadeCacheKey::Family { family.name, family.kind };
        }),
        hasComplexFontSelector ? fontSelector->uniqueId() : 0,
        hasComplexFontSelector ? fontSelector->version() : 0,
        hasComplexFontSelector,
        description.kerning(),
        description.textRenderingMode(),
        description.textSpacingTrim(),
        description.script(),
        description.nonCJKGlyphOrientation(),
        description.fontSynthesisSmallCaps(),
        description.variantEmoji(),
        description.variantCaps(),
        description.variantAlternates(),
        description.fontPalette(),
        description.fontSizeAdjust(),
        description.hasFontVariantOrFeatureSettings(),
    };
}

Ref<FontCascadeFonts> FontCascadeCache::retrieveOrAddCachedFonts(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    auto fontDescription = resolveFontDescription(description);
    auto key = makeFontCascadeCacheKey(description, fontDescription, fontSelector);
    auto addResult = m_entries.add(key, nullptr);
    if (!addResult.isNewEntry)
        return addResult.iterator->value->fonts.get();

    auto& newEntry = addResult.iterator->value;
    newEntry = makeUnique<FontCascadeCacheEntry>(FontCascadeCacheEntry { WTF::move(key), FontCascadeFonts::create(WTF::move(fontDescription)) });
    Ref<FontCascadeFonts> fonts = newEntry->fonts.get();

#if !ENABLE(SMALL_FONT_CASCADE_CACHE)
    static constexpr unsigned unreferencedPruneInterval = 1000;
    static constexpr int maximumEntries = 5000;
#else
    static constexpr unsigned unreferencedPruneInterval = 50;
    static constexpr int maximumEntries = 400;
#endif
    static unsigned pruneCounter;
    // Referenced FontCascadeFonts would exist anyway so pruning them saves little memory.
    if (!(++pruneCounter % unreferencedPruneInterval))
        pruneUnreferencedEntries();
    // Prevent pathological growth.
    if (m_entries.size() > maximumEntries)
        m_entries.remove(m_entries.random());
    return fonts;
}

} // namespace WebCore
