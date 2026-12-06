/*
 * (C) 1999-2003 Lars Knoll (knoll@kde.org)
 * (C) 2002-2003 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2002-2022 Apple Inc. All rights reserved.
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
 */

#pragma once

#include <WebCore/CSSURL.h>
#include <WebCore/CachedCSSStyleSheet.h>
#include <WebCore/CachedResourceHandle.h>
#include <WebCore/CachedStyleSheetClient.h>
#include <WebCore/MediaQuery.h>
#include <WebCore/StyleRule.h>
#include <WebCore/StyleSheetContents.h>
#include <wtf/TypeCasts.h>

namespace WebCore {

class CachedCSSStyleSheet;

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(StyleRuleImport);
class StyleRuleImport final : public StyleRuleBase, public CanMakeWeakPtr<StyleRuleImport> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(StyleRuleImport, StyleRuleImport);
public:
    struct SupportsCondition {
        RefPtr<StringImpl> text;
        bool conditionMatches { true };
    };

    NODELETE static Ref<StyleRuleImport> create(CSS::URL&&, MQ::MediaQueryList&&, std::optional<CascadeLayerName>&&, SupportsCondition&&);
    ~StyleRuleImport();

    Ref<StyleRuleImport> copy() const { RELEASE_ASSERT_NOT_REACHED(); }

    StyleSheetContents* parentStyleSheet() const { return m_parentStyleSheet; }
    void setParentStyleSheet(StyleSheetContents* sheet) { ASSERT(sheet); m_parentStyleSheet = sheet; }
    void clearParentStyleSheet() { m_parentStyleSheet = nullptr; }
    void cancelLoad();

    const RefPtr<StringImpl>& href() const LIFETIME_BOUND { return m_url.specified; }
    const CSS::URLModifiers& modifiers() const LIFETIME_BOUND { return m_url.modifiers; }
    StyleSheetContents* styleSheet() const LIFETIME_BOUND { return m_styleSheet.get(); }

    NODELETE bool isLoading() const;
    
    const MQ::MediaQueryList& mediaQueries() const LIFETIME_BOUND { return MQ::sourceOrEmpty(m_mediaQueries); }
    const Box<const MQ::MediaQueryList>& sharedMediaQueries() const LIFETIME_BOUND { return m_mediaQueries; }
    void setMediaQueries(MQ::MediaQueryList&& queries) { m_mediaQueries = MQ::makeShared(WTF::move(queries)); }

    void requestStyleSheet();
    const CachedCSSStyleSheet* cachedCSSStyleSheet() const LIFETIME_BOUND { return m_cachedSheet.get(); }

    const std::optional<CascadeLayerName>& cascadeLayerName() const LIFETIME_BOUND { return m_cascadeLayerName; }
    const RefPtr<StringImpl>& supportsText() const LIFETIME_BOUND { return m_supportsCondition.text; }
    bool supportsMatches() const { return m_supportsCondition.conditionMatches; }

private:
    // NOTE: We put the CachedStyleSheetClient in a member instead of inheriting from it
    // to avoid adding a vptr to StyleRuleImport.
    class ImportedStyleSheetClient final : public CachedStyleSheetClient {
    public:
        explicit ImportedStyleSheetClient(StyleRuleImport& ownerRule)
            : m_ownerRule(ownerRule)
        { }
        virtual ~ImportedStyleSheetClient() = default;
        void setCSSStyleSheet(StringImpl* href, const URL& baseURL, ASCIILiteral charset, const CachedCSSStyleSheet& sheet) final
        {
            protect(m_ownerRule)->setCSSStyleSheet(href, baseURL, charset, sheet);
        }

        // CachedResourceClient.
        void ref() const final { m_ownerRule->ref(); }
        void deref() const final { m_ownerRule->deref(); }

    private:
        WeakRef<StyleRuleImport> m_ownerRule;
    };

    void setCSSStyleSheet(StringImpl* href, const URL& baseURL, ASCIILiteral charset, const CachedCSSStyleSheet&);
    friend class ImportedStyleSheetClient;

    StyleRuleImport(CSS::URL&&, MQ::MediaQueryList&&, std::optional<CascadeLayerName>&&, SupportsCondition&&);

    WeakPtr<StyleSheetContents> m_parentStyleSheet;

    ImportedStyleSheetClient m_styleSheetClient;
    CSS::URL m_url;
    Box<const MQ::MediaQueryList> m_mediaQueries;
    RefPtr<StyleSheetContents> m_styleSheet;
    std::optional<CascadeLayerName> m_cascadeLayerName;
    CachedResourceHandle<CachedCSSStyleSheet> m_cachedSheet;
    bool m_loading { false };
    SupportsCondition m_supportsCondition;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::StyleRuleImport)
    static bool isType(const WebCore::StyleRuleBase& rule) { return rule.isImportRule(); }
SPECIALIZE_TYPE_TRAITS_END()
