/**
 * (C) 1999-2003 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "StyleSheetList.h"

#include "CSSStyleSheet.h"
#include "Document.h"
#include "HTMLNames.h"
#include "HTMLStyleElement.h"
#include "JSStyleSheetList.h"
#include "ShadowRoot.h"
#include "StyleDocumentScope.h"
#include <wtf/text/WTFString.h>

namespace WebCore {

using namespace HTMLNames;

WEBCORE_MAKE_GC_ALLOCATED_IMPL(StyleSheetList);

// Its owners hold it in a GCMember: GCMember<StyleSheetList> must be the traced kind (P3R-11).
static_assert(GCMemberTraits<StyleSheetList>::kind == GCMemberKind::GC);

Ref<StyleSheetList> StyleSheetList::create(Document& document)
{
    return adoptRef(*new StyleSheetList(document));
}

Ref<StyleSheetList> StyleSheetList::create(ShadowRoot& shadowRoot)
{
    return adoptRef(*new StyleSheetList(shadowRoot));
}

StyleSheetList::StyleSheetList(Document& document)
{
    didConstructGCRoot(this);
    m_document.set(*this, &document);
}

StyleSheetList::StyleSheetList(ShadowRoot& shadowRoot)
{
    didConstructGCRoot(this);
    m_shadowRoot.set(*this, &shadowRoot);
}

StyleSheetList::~StyleSheetList() = default;

// The owner is alive: this list traces it.
template<typename Func>
auto StyleSheetList::callOnStyleSheets(NOESCAPE const Func& apply) const
{
    if (auto* document = m_document.get())
        return apply(protect(document->styleScope())->styleSheetsForStyleSheetList());
    return apply(protect(m_shadowRoot->styleScope())->styleSheetsForStyleSheetList());
}

Node* StyleSheetList::ownerNode() const
{
    if (auto* document = m_document.get())
        return document;
    return m_shadowRoot.get();
}

unsigned StyleSheetList::length() const
{
    return callOnStyleSheets([](auto& sheets) {
        return sheets.size();
    });
}

RefPtr<StyleSheet> StyleSheetList::item(unsigned index) const
{
    return callOnStyleSheets([index](auto& sheets) -> RefPtr<StyleSheet> {
        return index < sheets.size() ? sheets[index].ptr() : nullptr;
    });
}

RefPtr<CSSStyleSheet> StyleSheetList::namedItem(const AtomString& name) const
{
    // Support the named getter on document for backwards compatibility.
    auto* document = m_document.get();
    if (!document)
        return nullptr;

    // IE also supports retrieving a stylesheet by name, using the name/id of the <style> tag
    // (this is consistent with all the other collections)
    // ### Bad implementation because returns a single element (are IDs always unique?)
    // and doesn't look for name attribute.
    // But unicity of stylesheet ids is good practice anyway ;)
    if (RefPtr element = dynamicDowncast<HTMLStyleElement>(document->getElementById(name)))
        return element->sheet();
    return nullptr;
}

bool StyleSheetList::isSupportedPropertyName(const AtomString& name) const
{
    return !!namedItem(name);
}

Vector<AtomString> StyleSheetList::supportedPropertyNames()
{
    // FIXME: Should be implemented.
    return { };
}

} // namespace WebCore
