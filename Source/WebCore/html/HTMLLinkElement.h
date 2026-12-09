/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2003-2017 Apple Inc. All rights reserved.
 * Copyright (C) 2011 Google Inc. All rights reserved.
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

#include <WebCore/CSSStyleSheet.h>
#include <WebCore/CachedResourceHandle.h>
#include <WebCore/CachedStyleSheetClient.h>
#include <WebCore/DOMTokenList.h>
#include <WebCore/HTMLElement.h>
#include <WebCore/LinkLoader.h>
#include <WebCore/LinkLoaderClient.h>
#include <WebCore/LinkRelAttribute.h>
#include <wtf/CheckedPtr.h>

namespace WebCore {

class DOMTokenList;
class ExpectIdTargetObserver;
class HTMLLinkElement;
class Page;
struct CSSParserContext;

enum class RequestPriority : uint8_t;

template<typename T, typename Counter> class EventSender;
using LinkEventSender = EventSender<HTMLLinkElement, WeakPtrImplWithEventTargetData>;

class HTMLLinkElement final : public HTMLElement, public CachedStyleSheetClient, public LinkLoaderClient {
    WEBCORE_MAKE_NODE_ALLOCATED(HTMLLinkElement);
public:
    template<typename Visitor> void visitGCMembers(Visitor&) const; // + its GCMembers (phase3-spec §8.2)
    // Weak pointer factories besides EventTarget's, cleared when a GC finds the node dead (phase3-spec §7.4).
    using GCWeakPtrBases = GCWeakPtrBaseList<CachedResourceClient, LinkLoaderClient>;
    USING_CAN_MAKE_WEAKPTR(HTMLElement);

    static HTMLLinkElement& create(const QualifiedName&, Document&, bool createdByParser);
    virtual ~HTMLLinkElement();

    // CachedResourceClient.
    void ref() const final { HTMLElement::ref(); }
    void deref() const final { HTMLElement::deref(); }

    URL href() const;
    NODELETE WEBCORE_EXPORT const AtomString& rel() const;

    AtomString target() const final;

    NODELETE const AtomString& type() const;

    NODELETE std::optional<LinkIconType> iconType() const;

    CSSStyleSheet* sheet() const LIFETIME_BOUND { return m_sheet.get(); }

    NODELETE bool styleSheetIsLoading() const;

    bool isDisabled() const { return m_disabledState == Disabled; }
    bool isEnabledViaScript() const { return m_disabledState == EnabledViaScript; }
    DOMTokenList& sizes();

    WEBCORE_EXPORT bool mediaAttributeMatches() const;

    WEBCORE_EXPORT String crossOrigin() const;
    WEBCORE_EXPORT String as() const;

    void dispatchPendingEvent(LinkEventSender*, const AtomString& eventType);
    static void dispatchPendingLoadEvents(Page*);

    WEBCORE_EXPORT DOMTokenList& relList();
    WEBCORE_EXPORT DOMTokenList& blocking();

#if ENABLE(APPLICATION_MANIFEST)
    bool isApplicationManifest() const { return m_relAttribute.isApplicationManifest; }
#endif

    void allowPrefetchLoadAndErrorForTesting() { m_allowPrefetchLoadAndErrorForTesting = true; }

    String referrerPolicyForBindings() const;
    ReferrerPolicy referrerPolicy() const;

    String fetchPriorityForBindings() const;
    RequestPriority fetchPriority() const;

    // If element is specified, checks if that Element satisfies the link.
    // Otherwise checks if any Element in the tree does.
    void processInternalResourceLink(Element* = nullptr);

private:
    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) final;

    bool shouldLoadLink() final;
    void process();
    static void processCallback(Node*);
    void clearSheet();

    void potentiallyBlockRendering();
    void unblockRendering();
    NODELETE bool isImplicitlyPotentiallyRenderBlocking() const;

    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) final;
    void postConnectionSteps() final;
    void removingSteps(RemovalType, ContainerNode&) final;

    void initializeStyleSheet(Ref<StyleSheetContents>&&, const CachedCSSStyleSheet&, const CSSParserContext&);

    // from CachedResourceClient
    void setCSSStyleSheet(const String& href, const URL& baseURL, ASCIILiteral charset, const CachedCSSStyleSheet&) final;
    bool sheetLoaded() final;
    void notifyLoadedSheetAndAllCriticalSubresources(bool errorOccurred) final;
    void startLoadingDynamicSheet() final;

    void linkLoaded() final;
    void linkLoadingErrored() final;

    bool isAlternate() const { return m_disabledState == Unset && m_relAttribute.isAlternate; }
    
    void setDisabledState(bool);

    NODELETE bool isURLAttribute(const Attribute&) const final;

    HTMLLinkElement(const QualifiedName&, Document&, bool createdByParser);

    void addSubresourceAttributeURLs(OrderedHashSet<URL>&) const final;

    void finishParsingChildren() final;

    String debugDescription() const final;

    enum class PendingSheetType : uint8_t { Unknown, Active, Inactive };
    void addPendingSheet(PendingSheetType);

    void removePendingSheet();

    const Ref<LinkLoader> m_linkLoader;
    // Raw: this element and its tree scope's Style::Scope die together when the whole tree dies, and are destroyed in
    // either order; releasing a CheckedPtr to an already destroyed (zeroed) scope crashes. Set only while connected.
    Style::Scope* m_styleScope { nullptr };
    CachedResourceHandle<CachedCSSStyleSheet> m_cachedSheet;
    RefPtr<CSSStyleSheet> m_sheet;
    enum DisabledState : uint8_t {
        Unset,
        EnabledViaScript,
        Disabled
    };

    String m_type;
    String m_media;
    URL m_url;
    GCMember<DOMTokenList> m_sizes; // Traced (visitGCMembers).
    GCMember<DOMTokenList> m_relList; // Traced (visitGCMembers).
    GCMember<DOMTokenList> m_blockingList; // Traced (visitGCMembers).
    std::unique_ptr<ExpectIdTargetObserver> m_expectIdTargetObserver;
    DisabledState m_disabledState;
    LinkRelAttribute m_relAttribute;
    bool m_loading : 1;
    bool m_createdByParser : 1;
    bool m_loadedResource : 1;
    bool m_isHandlingBeforeLoad : 1;
    bool m_allowPrefetchLoadAndErrorForTesting : 1;
    bool m_isRenderBlocking : 1 { false };
    PendingSheetType m_pendingSheetType;
};

}
