/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 *           (C) 2006 Alexey Proskuryakov (ap@webkit.org)
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) 2008, 2009, 2011, 2012 Google Inc. All rights reserved.
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) Research In Motion Limited 2010-2011. All rights reserved.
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
#include "ExtensionStyleSheets.h"

#include "CSSStyleSheet.h"
#include "DocumentPage.h"
#include "Element.h"
#include "FrameDestructionObserverInlines.h"
#include "HTMLLinkElement.h"
#include "HTMLStyleElement.h"
#include "ProcessingInstruction.h"
#include "SVGStyleElement.h"
#include "Settings.h"
#include "StyleDocumentScope.h"
#include "StyleInvalidator.h"
#include "StyleResolver.h"
#include "StyleSheetContents.h"
#include "StyleSheetList.h"
#include "UserContentController.h"
#include "UserContentURLPattern.h"
#include "UserStyleSheet.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ExtensionStyleSheets);

#if ENABLE(CONTENT_EXTENSIONS)
using namespace ContentExtensions;
#endif
using namespace HTMLNames;

ExtensionStyleSheets::ExtensionStyleSheets(Document& document)
    : m_document(document)
{
}

ExtensionStyleSheets::~ExtensionStyleSheets() = default;

static Ref<CSSStyleSheet> createExtensionsStyleSheet(Document& document, const URL& url, StringImpl* text, UserStyleLevel level)
{
    auto contents = StyleSheetContents::create(url.string(), CSSParserContext(document, url));
    auto styleSheet = CSSStyleSheet::create(contents.get(), document, true);

    contents->setIsUserStyleSheet(level == UserStyleLevel::User);
    contents->parseString(text);

    return styleSheet;
}

CSSStyleSheet* ExtensionStyleSheets::pageUserSheet()
{
    if (m_pageUserSheet)
        return m_pageUserSheet.get();
    
    RefPtr owningPage = m_document->page();
    if (!owningPage)
        return nullptr;
    
    RefPtr<StringImpl> userSheetText = owningPage->userStyleSheet();
    if (isEmpty(userSheetText))
        return nullptr;
    
    m_pageUserSheet = createExtensionsStyleSheet(protect(m_document), m_document->settings().userStyleSheetLocation(), userSheetText, UserStyleLevel::User);

    return m_pageUserSheet.get();
}

void ExtensionStyleSheets::clearPageUserSheet()
{
    if (m_pageUserSheet) {
        m_pageUserSheet = nullptr;
        protect(m_document->styleScope())->didChangeExtensionStyleSheets();
    }
}

void ExtensionStyleSheets::updatePageUserSheet()
{
    clearPageUserSheet();
    if (pageUserSheet())
        protect(m_document->styleScope())->didChangeExtensionStyleSheets();
}

const Vector<Ref<CSSStyleSheet>>& ExtensionStyleSheets::injectedUserStyleSheets() const
{
    updateInjectedStyleSheetCache();
    return m_injectedUserStyleSheets;
}

const Vector<Ref<CSSStyleSheet>>& ExtensionStyleSheets::injectedAuthorStyleSheets() const
{
    updateInjectedStyleSheetCache();
    return m_injectedAuthorStyleSheets;
}

void ExtensionStyleSheets::updateInjectedStyleSheetCache() const
{
    if (m_injectedStyleSheetCacheValid)
        return;

    m_injectedStyleSheetCacheValid = true;
    m_injectedUserStyleSheets.clear();
    m_injectedAuthorStyleSheets.clear();
    m_injectedStyleSheetToSource.clear();

    Ref document = m_document;
    RefPtr owningPage = document->page();
    if (!owningPage)
        return;

    auto addStyleSheet = [&](const URL& url, StringImpl* source, UserStyleLevel level) {
        Ref sheet = createExtensionsStyleSheet(document, url, source, level);

        m_injectedStyleSheetToSource.set(sheet.copyRef(), source);

        if (sheet->contents().isUserStyleSheet())
            m_injectedUserStyleSheets.append(WTF::move(sheet));
        else
            m_injectedAuthorStyleSheets.append(WTF::move(sheet));
    };

    auto shouldInjectStyleSheet = [&](const UserStyleSheet& userStyleSheet) {
        if (userStyleSheet.injectedFrames() == UserContentInjectedFrames::InjectInTopFrameOnly && document->ownerElement())
            return false;

        auto url = document->url();

        if (RefPtr parentDocument = document->parentDocument()) {
            switch (userStyleSheet.matchParentFrame()) {
            case UserContentMatchParentFrame::ForOpaqueOrigins:
                if (url.protocolIsAbout() || url.protocolIsBlob() || url.protocolIsData())
                    url = parentDocument->url();
                break;

            case UserContentMatchParentFrame::ForAboutBlank:
                if (url.isAboutBlank())
                    url = parentDocument->url();
                break;

            case UserContentMatchParentFrame::Never:
                break;
            }
        }

        return UserContentURLPattern::matchesPatterns(url, userStyleSheet.allowlist(), userStyleSheet.blocklist());
    };

    for (const auto& userStyleSheet : m_pageSpecificStyleSheets) {
        if (shouldInjectStyleSheet(userStyleSheet))
            addStyleSheet(userStyleSheet.url(), userStyleSheet.source(), userStyleSheet.level());
    }

    RefPtr frame = document->frame();
    RefPtr userContentProvider = frame ? frame->userContentProvider() : nullptr;

    auto shouldApplyPageScopedStyleSheet = [&](const UserStyleSheet& userStyleSheet) {
        // A page-scoped sheet is injected once into the page's current documents, so later ones need it applied again.
        if (!userStyleSheet.persistsAcrossDocuments() || userStyleSheet.pageID() != owningPage->identifier())
            return false;

        // The document already has it, so skip.
        return !m_pageSpecificStyleSheets.containsIf([&](auto& pageSpecificStyleSheet) {
            return pageSpecificStyleSheet.url() == userStyleSheet.url();
        });
    };

    userContentProvider->forEachUserStyleSheet([&](const UserStyleSheet& userStyleSheet) {
        if (userStyleSheet.pageID() && !shouldApplyPageScopedStyleSheet(userStyleSheet))
            return;

        if (!shouldInjectStyleSheet(userStyleSheet))
            return;

        addStyleSheet(userStyleSheet.url(), userStyleSheet.source(), userStyleSheet.level());
    });
}

void ExtensionStyleSheets::injectPageSpecificUserStyleSheet(const UserStyleSheet& userStyleSheet)
{
    m_pageSpecificStyleSheets.append(userStyleSheet);
    invalidateInjectedStyleSheetCache();
}

void ExtensionStyleSheets::removePageSpecificUserStyleSheet(const UserStyleSheet& userStyleSheet)
{
    bool removedStyleSheet = m_pageSpecificStyleSheets.removeFirstMatching([&](const auto& styleSheet) {
        return styleSheet.url() == userStyleSheet.url();
    });

    if (removedStyleSheet)
        invalidateInjectedStyleSheetCache();
}

void ExtensionStyleSheets::setQuirkStyleSheets(Vector<RefPtr<StringImpl>>&& sources)
{
    if (contentEquals(m_quirkStyleSheetSources, sources))
        return;

    for (auto& sheet : m_quirkStyleSheets)
        sheet->detachFromDocument();

    m_quirkStyleSheetSources = WTF::move(sources);
    m_quirkStyleSheets = m_quirkStyleSheetSources.map([&](auto& source) {
        return createExtensionsStyleSheet(protect(m_document), { }, source, UserStyleLevel::Author);
    });

    protect(m_document->styleScope())->didChangeExtensionStyleSheets();
}

bool ExtensionStyleSheets::hasCachedInjectedStyleSheets() const
{
    return !m_injectedUserStyleSheets.isEmpty()
        || !m_injectedAuthorStyleSheets.isEmpty()
        || !m_injectedStyleSheetToSource.isEmpty();
}

void ExtensionStyleSheets::invalidateInjectedStyleSheetCache()
{
    m_injectedStyleSheetCacheValid = false;
    protect(m_document->styleScope())->didChangeExtensionStyleSheets();
}

void ExtensionStyleSheets::addUserStyleSheet(Ref<StyleSheetContents>&& userSheet)
{
    ASSERT(userSheet.get().isUserStyleSheet());
    Ref document = m_document;
    m_userStyleSheets.append(CSSStyleSheet::create(WTF::move(userSheet), document));
    document->styleScope().didChangeExtensionStyleSheets();
}

void ExtensionStyleSheets::addAuthorStyleSheetForTesting(Ref<StyleSheetContents>&& authorSheet)
{
    ASSERT(!authorSheet.get().isUserStyleSheet());
    Ref document = m_document;
    m_authorStyleSheetsForTesting.append(CSSStyleSheet::create(WTF::move(authorSheet), document));
    document->styleScope().didChangeExtensionStyleSheets();
}

#if ENABLE(CONTENT_EXTENSIONS)
void ExtensionStyleSheets::addDisplayNoneSelector(StringImpl* identifier, StringImpl* selector, uint32_t selectorID)
{
    Ref document = m_document;
    auto result = m_contentExtensionSelectorSheets.ensure(identifier, [&] {
        return ContentExtensionStyleSheet::create(protect(document));
    });
    if (result.isNewEntry)
        m_userStyleSheets.append(protect(result.iterator->value->styleSheet()));

    if (protect(result.iterator->value)->addDisplayNoneSelector(selector, selectorID))
        document->styleScope().didChangeExtensionStyleSheets();
}

void ExtensionStyleSheets::maybeAddContentExtensionSheet(StringImpl* identifier, StyleSheetContents& sheet)
{
    ASSERT(sheet.isUserStyleSheet());

    if (m_contentExtensionSheets.contains(identifier))
        return;

    Ref document = m_document;
    Ref cssSheet = CSSStyleSheet::create(sheet, document);
    m_contentExtensionSheets.set(identifier, cssSheet.copyRef());
    m_userStyleSheets.append(WTF::move(cssSheet));
    document->styleScope().didChangeExtensionStyleSheets();

}
#endif // ENABLE(CONTENT_EXTENSIONS)

RefPtr<StringImpl> ExtensionStyleSheets::contentForInjectedStyleSheet(CSSStyleSheet& styleSheet) const
{
    auto iterator = m_injectedStyleSheetToSource.find(styleSheet);
    if (iterator == m_injectedStyleSheetToSource.end())
        return nullptr;
    return iterator->value;
}

void ExtensionStyleSheets::detachFromDocument()
{
    if (m_pageUserSheet)
        protect(m_pageUserSheet)->detachFromDocument();
    for (auto& sheet : m_injectedUserStyleSheets)
        sheet->detachFromDocument();
    for (auto& sheet :  m_injectedAuthorStyleSheets)
        sheet->detachFromDocument();
    for (auto& sheet : m_userStyleSheets)
        sheet->detachFromDocument();
    for (auto& sheet : m_authorStyleSheetsForTesting)
        sheet->detachFromDocument();
    for (auto& sheet : m_quirkStyleSheets)
        sheet->detachFromDocument();
}

}
