/*
 * Copyright (C) 2006-2023 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <WebCore/Font.h>
#include <WebCore/FontCascadeDescription.h>
#include <WebCore/FontRanges.h>
#include <WebCore/GlyphBuffer.h>
#include <WebCore/GlyphPage.h>
#include <WebCore/StyleFontVariantEmoji.h>
#include <WebCore/TextMeasurementCache.h>
#include <WebCore/TextRun.h>
#include <wtf/BitSet.h>
#include <wtf/CheckedPtr.h>
#include <wtf/CurrentThread.h>
#include <wtf/EnumeratedArray.h>
#include <wtf/Forward.h>
#include <wtf/Function.h>
#include <wtf/HashFunctions.h>
#include <wtf/HashMap.h>
#include <wtf/HashTraits.h>
#include <wtf/MainThread.h>
#include <wtf/Platform.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/TriState.h>
#include <wtf/UniqueRef.h>
#include <wtf/unicode/CharacterNames.h>

namespace WTF {
class TextStream;
}

namespace WebCore {

class CSSFontSelector;
class FontPlatformData;
class GraphicsContext;
class IntRect;
class MixedFontGlyphPage;

struct ShapedText;
struct ShapedTextAndDisplayList;

struct GlyphOverflow {
    // FIXME: May need clearer&safer storage and names. See webkit.org/b/307002
    LayoutUnit left;
    LayoutUnit right;
    LayoutUnit top;
    LayoutUnit bottom;
    bool computeBounds { false };
};

struct GlyphGeometryCacheEntry : CanMakeCheckedPtr<GlyphGeometryCacheEntry> {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(GlyphGeometryCacheEntry);
    WTF_STRUCT_OVERRIDE_DELETE_FOR_CHECKED_PTR(GlyphGeometryCacheEntry);

    GlyphGeometryCacheEntry() = default;
    GlyphGeometryCacheEntry(GlyphGeometryCacheEntry&&) = default;
    GlyphGeometryCacheEntry& operator=(GlyphGeometryCacheEntry&&) = default;

    ~GlyphGeometryCacheEntry()
    {
        // For performance, entries are stored inline in the cache's hash tables rather than heap-allocated, since text measurement is hot.
        // As a result, they are not destroyed through WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR's operator delete, so check for dangling CheckedPtrs here instead.
        RELEASE_ASSERT(!checkedPtrCount());
        setDidBeginCheckedPtrDeletion();
    }

    Markable<float> width;
    Markable<GlyphOverflow> glyphOverflow;
};

struct CharacterAdvancesCacheEntry {
    static constexpr unsigned maxLength = 16;
    static constexpr unsigned maxCacheSize = 4096;

    std::array<float, maxLength> advances { };
    WTF::BitSet<maxLength, uint16_t> codeUnitsWithGlyph; // Bit i is set when code unit i has a glyph of its own.
    bool isComputed { false };
};

namespace ShapedTextCacheDefaults {
// This is tuned for Canvas text operations (fillText, strokeText)
static constexpr int initialInterval = -3; // Cache immediately, no countdown
static constexpr int minInterval = -3; // After a hit, cache the next 3 attempts
static constexpr int maxInterval = -3; // Never ramp up sampling, stay aggressive
static constexpr unsigned maxSize = 3000; // Shaped text entries are large due to GlyphBuffer
static constexpr unsigned maxTextLength = 128; // Larger than default to cache longer canvas text
}

} // namespace WebCore

namespace WTF {

template<>
struct MarkableTraits<WebCore::GlyphOverflow> {
    static constexpr bool isEmptyValue(const WebCore::GlyphOverflow& value)
    {
        return MarkableTraits<WebCore::LayoutUnit>::isEmptyValue(value.left);
    }

    static constexpr WebCore::GlyphOverflow emptyValue()
    {
        return { .left = MarkableTraits<WebCore::LayoutUnit>::emptyValue(), .right = { }, .top = { }, .bottom = { }, .computeBounds = { } };
    }
};

} // namespace WTF

namespace WebCore {

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(FontCascadeFonts);
class FontCascadeFonts : public RefCounted<FontCascadeFonts> {
    WTF_MAKE_NONCOPYABLE(FontCascadeFonts);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(FontCascadeFonts, FontCascadeFonts);
public:
    static Ref<FontCascadeFonts> create(FontDescription&& description) { return adoptRef(*new FontCascadeFonts(WTF::move(description))); }
    static Ref<FontCascadeFonts> createForPlatformFont(FontDescription&& description, const FontPlatformData& platformData) { return adoptRef(*new FontCascadeFonts(WTF::move(description), platformData)); }

    WEBCORE_EXPORT ~FontCascadeFonts();

    const FontDescription& fontDescription() const LIFETIME_BOUND { return m_fontDescription; }

    GlyphData glyphDataForCharacter(char32_t, bool mirror, const FontCascadeDescription&, CSSFontSelector*, FontVariant, std::optional<ResolvedEmojiPolicy> = std::nullopt);
    std::optional<char32_t> capitalForSynthesizedSmallCaps(char32_t, const FontCascadeDescription&, CSSFontSelector*);

    RefPtr<const Font> fontForCombiningCharacterSequence(StringView, const FontCascadeDescription&, CSSFontSelector*, std::optional<char32_t>& matchedPrecomposedCharacter);

    std::optional<GlyphData> emphasisMarkGlyphData(const AtomString&, const FontCascadeDescription&, CSSFontSelector*);
    const Font* fontForEmphasisMark(const AtomString&, const FontCascadeDescription&, CSSFontSelector*);

    bool isFixedPitch(const FontCascadeDescription&, CSSFontSelector*);

    bool canTakeFixedPitchFastContentMeasuring(const FontCascadeDescription&, CSSFontSelector*);
    NODELETE TriState cachedCanTakeFixedPitchFastContentMeasuring() const
    {
        return m_canTakeFixedPitchFastContentMeasuring;
    }

    bool isLoadingCustomFonts() const;

    // FIXME: It should be possible to combine fontSelectorVersion and generation.
    unsigned generation() const { return m_generation; }

    using GlyphGeometryCache = TextMeasurementCache<GlyphGeometryCacheEntry>;
    GlyphGeometryCache& glyphGeometryCache() LIFETIME_BOUND { return m_glyphGeometryCache; }
    const GlyphGeometryCache& glyphGeometryCache() const LIFETIME_BOUND { return m_glyphGeometryCache; }

    using CachedShapedTextAndDisplayList = std::unique_ptr<ShapedTextAndDisplayList>;
    using ShapedTextCache = TextMeasurementCache<
        CachedShapedTextAndDisplayList,
        ShapedTextCacheDefaults::initialInterval,
        ShapedTextCacheDefaults::minInterval,
        ShapedTextCacheDefaults::maxInterval,
        ShapedTextCacheDefaults::maxTextLength,
        ShapedTextCacheDefaults::maxTextLength, // InlineKeyCapacity == MaxTextLength: keep every entry inline, out-of-line table intentionally unused.
        ShapedTextCacheDefaults::maxSize
    >;
    ShapedTextCache& shapedTextCache() LIFETIME_BOUND { return m_shapedTextCache; }
    const ShapedTextCache& shapedTextCache() const LIFETIME_BOUND { return m_shapedTextCache; }
    void clearShapedTextCache();

    const ShapedText* getOrCreateCachedShapedText(const TextRun&, const FontCascade&);
    ShapedTextAndDisplayList* getOrCreateCachedShapedTextAndDisplayList(const TextRun&, const FontCascade&);

    using CharacterAdvancesCache = TextMeasurementCache<
        CharacterAdvancesCacheEntry,
        TextMeasurementCacheDefaults::minInterval,
        TextMeasurementCacheDefaults::minInterval,
        TextMeasurementCacheDefaults::minInterval,
        CharacterAdvancesCacheEntry::maxLength,
        CharacterAdvancesCacheEntry::maxLength,
        CharacterAdvancesCacheEntry::maxCacheSize
    >;
    CharacterAdvancesCache& characterAdvancesCache() LIFETIME_BOUND { return m_characterAdvancesCache; }

    const Font& primaryFont(const FontCascadeDescription&, CSSFontSelector*);
    NODELETE const Font* cachedPrimaryFont() const { return m_cachedPrimaryFont.get(); }

    std::optional<float> ideogramWidth(const FontCascadeDescription&, CSSFontSelector*);
    WEBCORE_EXPORT const FontRanges& realizeFallbackRangesAt(const FontCascadeDescription&, CSSFontSelector*, unsigned fallbackIndex);

    void pruneSystemFallbacks();

    void addSystemFallbackFont(Ref<Font>&&);

    // Only visits fonts that have already been realized; never triggers realization/loading.
    void forEachRealizedFont(NOESCAPE const Function<void(const Font&)>&) const;

private:
    explicit FontCascadeFonts(FontDescription&&);
    FontCascadeFonts(FontDescription&&, const FontPlatformData&);

    static ResolvedEmojiPolicy resolveEmojiPolicy(Style::FontVariantEmoji, char32_t);

    GlyphData glyphDataForCharacter(char32_t, const FontCascadeDescription&, CSSFontSelector*, FontVariant, ResolvedEmojiPolicy);
    GlyphData glyphDataForSystemFallback(char32_t, const FontCascadeDescription&, CSSFontSelector*, FontVariant, ResolvedEmojiPolicy, bool systemFallbackShouldBeInvisible);
    GlyphData glyphDataForVariant(char32_t, const FontCascadeDescription&, CSSFontSelector*, FontVariant, ResolvedEmojiPolicy, unsigned fallbackIndex = 0);

    const FontRanges& appendRealizedFallbackRanges(UniqueRef<FontRanges>&&);

    WEBCORE_EXPORT void determinePitch(const FontCascadeDescription&, CSSFontSelector*);
    WEBCORE_EXPORT void determineCanTakeFixedPitchFastContentMeasuring(const FontCascadeDescription&, CSSFontSelector*);

    FontDescription m_fontDescription;

    // Realized ranges are held by reference across calls that can realize
    // further fallbacks, so they are stored indirectly, and must never move.
    // A null range indicates we reached the end of our sources.
    Vector<UniqueRef<FontRanges>, 1> m_realizedFallbackRanges;
    unsigned m_lastRealizedFallbackIndex { 0 }; // Index into fallback sources (specified and system).

    class GlyphPageCacheEntry {
    public:
        GlyphPageCacheEntry();
        GlyphPageCacheEntry(RefPtr<GlyphPage>&&);
        GlyphPageCacheEntry(GlyphPageCacheEntry&&) = default;
        GlyphPageCacheEntry& operator=(GlyphPageCacheEntry&&) = default;
        ~GlyphPageCacheEntry();

        NODELETE GlyphData glyphDataForCharacter(char32_t);

        void setSingleFontPage(RefPtr<GlyphPage>&&);
        void setGlyphDataForCharacter(char32_t, GlyphData);

        bool isNull() const { return !m_singleFont && !m_mixedFont; }
        bool isMixedFont() const { return !!m_mixedFont; }

    private:
        // Only one of these is non-null.
        RefPtr<GlyphPage> m_singleFont;
        std::unique_ptr<MixedFontGlyphPage> m_mixedFont;
    };

    EnumeratedArray<ResolvedEmojiPolicy, HashMap<unsigned, GlyphPageCacheEntry>, ResolvedEmojiPolicy::RequireEmoji> m_cachedPages;

    HashSet<Ref<Font>> m_systemFallbackFontSet;

    SingleThreadWeakPtr<const Font> m_cachedPrimaryFont;
    // The width stays unset when no font in the font-family list has U+6C34, so the flag records that it was computed.
    Markable<float> m_cachedIdeogramWidth;
    bool m_hasCachedIdeogramWidth { false };

    GlyphGeometryCache m_glyphGeometryCache;
    ShapedTextCache m_shapedTextCache;
    CharacterAdvancesCache m_characterAdvancesCache;

    unsigned short m_generation { 0 };
    PitchType m_pitch { PitchType::Unknown };
    bool m_isForPlatformFont { false };
    TriState m_canTakeFixedPitchFastContentMeasuring : 2 { TriState::Indeterminate };
#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    std::optional<uint32_t> m_creationThreadID;
#endif
};

inline bool FontCascadeFonts::isFixedPitch(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    if (m_pitch == PitchType::Unknown)
        determinePitch(description, fontSelector);
    return m_pitch == PitchType::Fixed;
}

inline bool FontCascadeFonts::canTakeFixedPitchFastContentMeasuring(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    if (m_canTakeFixedPitchFastContentMeasuring == TriState::Indeterminate)
        determineCanTakeFixedPitchFastContentMeasuring(description, fontSelector);
    return m_canTakeFixedPitchFastContentMeasuring == TriState::True;
}

inline const Font& FontCascadeFonts::primaryFont(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    ASSERT_WITH_SECURITY_IMPLICATION(m_creationThreadID ? *m_creationThreadID == currentThreadID() : isMainThread());
    if (!m_cachedPrimaryFont) {
        // CSS Fonts 4 §5.2: "The first available font [...] is defined to be the first font for which
        // the character U+0020 (space) is not excluded by a unicode-range [...]. Note: it does not
        // matter whether that font actually has a glyph for the space character."
        CheckedRef primaryRanges = realizeFallbackRangesAt(description, fontSelector, 0);
        m_cachedPrimaryFont = primaryRanges->glyphDataForCharacter(space, ExternalResourceDownloadPolicy::Allow).font.get();
        if (!m_cachedPrimaryFont && primaryRanges->hasRangeContaining(space))
            m_cachedPrimaryFont = primaryRanges->rangeAt(0).font(ExternalResourceDownloadPolicy::Allow);
        if (!m_cachedPrimaryFont || m_cachedPrimaryFont->isInterstitial()) {
            for (unsigned index = 1; ; ++index) {
                CheckedRef localRanges = realizeFallbackRangesAt(description, fontSelector, index);
                if (localRanges->isNull())
                    break;
                WeakPtr font = localRanges->glyphDataForCharacter(space, ExternalResourceDownloadPolicy::Forbid).font;
                if (font && !font->isInterstitial()) {
                    m_cachedPrimaryFont = WTF::move(font);
                    break;
                }
            }
        }
        // Last resort: all cascade fonts are loading or unavailable.
        if (!m_cachedPrimaryFont)
            m_cachedPrimaryFont = realizeFallbackRangesAt(description, fontSelector, 0).rangeAt(0).font(ExternalResourceDownloadPolicy::Forbid);

        auto fontSizeAdjust = description.fontSizeAdjust();
        fontSizeAdjust.resolveFromFontIfNeeded(m_fontDescription.usedSize(), m_cachedPrimaryFont->fontMetrics());
        m_fontDescription.setFontSizeAdjust(Style::toPlatform(fontSizeAdjust));
    }
    ASSERT(m_cachedPrimaryFont);
    return *m_cachedPrimaryFont;
}

WTF::TextStream& operator<<(WTF::TextStream&, const FontCascadeFonts&);

} // namespace WebCore
