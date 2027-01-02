/*
 * Copyright (C) 2007-2025 Apple Inc. All rights reserved.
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

#include "ActiveDOMObject.h"
#include "CSSFontFace.h"
#include "CSSFontFaceSet.h"
#include "CachedResourceHandle.h"
#include "Font.h"
#include "FontRanges.h"
#include "ScriptExecutionContext.h"
#include "StyleRule.h"
#include "Timer.h"
#include "WebKitFontFamilyNames.h"
#include <memory>
#include <wtf/Forward.h>
#include <wtf/HashSet.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RefPtr.h>
#include <wtf/UniqueRef.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

class CSSPrimitiveValue;
class CSSSegmentedFontFace;
class CSSValueList;
class CachedFont;
class FontCascadeDescription;
class FontDescription;
class ScriptExecutionContext;
struct FontFamily;

namespace Style {
struct FontPalette;
}

class CSSFontSelector final : public RefCountedAndCanMakeWeakPtr<CSSFontSelector>, public CSSFontFaceClient, public ActiveDOMObject {
public:
    static Ref<CSSFontSelector> create(ScriptExecutionContext&);
    virtual ~CSSFontSelector();

    // ActiveDOMObject, CSSFontFaceClient.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    USING_CAN_MAKE_WEAKPTR(CanMakeWeakPtr<CSSFontSelector>);

    NODELETE unsigned version() const { return m_version; }
    unsigned uniqueId() const { return m_uniqueId; }

    UniqueRef<FontRanges> fontRangesForFamily(const FontCascadeDescription&, const FontDescription&, const FontFamily&);
    size_t fallbackFontCount();
    RefPtr<Font> fallbackFontAt(const FontDescription&, size_t);

    void opportunisticallyStartFontDataURLLoading(const FontCascadeDescription&, const AtomString& family);

    void clearFonts();
    void emptyCaches();
    void buildStarted();
    void buildCompleted();

    void addFontFaceRule(StyleRuleFontFace&, bool isInitiatingElementInUserAgentShadowTree);
    void addFontPaletteValuesRule(const StyleRuleFontPaletteValues&);
    void addFontFeatureValuesRule(const StyleRuleFontFeatureValues&);

    void fontCacheInvalidated();

    NODELETE bool isEmpty() const;

    bool isSimpleFontSelectorForDescription() const;

    ScriptExecutionContext* scriptExecutionContext() const { return m_context.get(); }

    NODELETE FontFaceSet* fontFaceSetIfExists() LIFETIME_BOUND;
    FontFaceSet& fontFaceSet();
    CSSFontFaceSet& cssFontFaceSet() LIFETIME_BOUND { return m_cssFontFaceSet; }

    void loadPendingFonts();

    void updateStyleIfNeeded();

private:
    explicit CSSFontSelector(ScriptExecutionContext&);

    void fontsNeedUpdate();

    std::optional<AtomString> resolveGenericFamily(const FontCascadeDescription&, const AtomString& family);

    FontPalette lookupFontPalette(const AtomString& familyName, const Style::FontPalette&) const;
    FontFeatureSettings lookupAlternatesFeatures(const AtomString& familyName, const Style::FontVariantAlternates&) const;

    // CSSFontFaceClient
    void fontLoaded(CSSFontFace&) final;
    void updateStyleIfNeeded(CSSFontFace&) final;

    void fontModified();

    struct PendingFontFaceRule {
        const Ref<StyleRuleFontFace> styleRuleFontFace;
        bool isInitiatingElementInUserAgentShadowTree;
    };
    Vector<PendingFontFaceRule> m_stagingArea;

    WeakPtr<ScriptExecutionContext> m_context;
    const RefPtr<FontFaceSet> m_fontFaceSet;
    const Ref<CSSFontFaceSet> m_cssFontFaceSet;

    struct PaletteMapHash : DefaultHash<std::pair<AtomString, AtomString>> {
        static unsigned hash(const std::pair<AtomString, AtomString>& key)
        {
            return pairIntHash(ASCIICaseInsensitiveHash::hash(key.first), DefaultHash<AtomString>::hash(key.second));
        }

        static bool equal(const std::pair<AtomString, AtomString>& a, const std::pair<AtomString, AtomString>& b)
        {
            return ASCIICaseInsensitiveHash::equal(a.first, b.first) && DefaultHash<AtomString>::equal(a.second, b.second);
        }
    };
    HashMap<std::pair<AtomString, AtomString>, CustomFontPalette, PaletteMapHash> m_paletteMap;
    HashMap<String, Ref<FontFeatureValues>> m_featureValues;

    HashSet<Ref<CSSFontFace>> m_cssConnectionsPossiblyToRemove;
    HashSet<Ref<StyleRuleFontFace>> m_cssConnectionsEncounteredDuringBuild;

    const Ref<CSSFontFaceSet::FontModifiedObserver> m_fontModifiedObserver;

    unsigned m_uniqueId;
    unsigned m_version;
    bool m_creatingFont { false };
    bool m_buildIsUnderway { false };
    bool m_isStopped { false };
};

WTF::TextStream& operator<<(WTF::TextStream&, const CSSFontSelector&);

} // namespace WebCore
