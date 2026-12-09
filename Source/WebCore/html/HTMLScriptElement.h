/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2003-2017 Inc. All rights reserved.
 * Copyright (C) 2008 Nikolas Zimmermann <zimmermann@kde.org>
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

#include <WebCore/DOMTokenList.h>
#include <WebCore/HTMLElement.h>
#include <WebCore/ScriptElement.h>

namespace WebCore {

class TrustedScript;
class TrustedScriptURL;

enum class RequestPriority : uint8_t;

class HTMLScriptElement final : public HTMLElement, public ScriptElement {
    WEBCORE_MAKE_NODE_ALLOCATED(HTMLScriptElement);
public:
    template<typename Visitor> void visitGCMembers(Visitor&) const; // + its GCMembers (phase3-spec §8.2)
    // Weak pointer factories besides EventTarget's, cleared when a GC finds the node dead (phase3-spec §7.4).
    using GCWeakPtrBases = GCWeakPtrBaseList<ContextDestructionObserver>;
    static HTMLScriptElement& create(const QualifiedName&, Document&, bool wasInsertedByParser, bool alreadyStarted = false);

    String text() const { return scriptContent(); }
    WEBCORE_EXPORT void setText(String&&);
    ExceptionOr<void> setText(Variant<Ref<TrustedScript>, String>&&);

    using Node::setTextContent;
    ExceptionOr<void> setTextContent(std::optional<Variant<Ref<TrustedScript>, String>>&&);

    using HTMLElement::setInnerText;
    ExceptionOr<void> setInnerText(Variant<Ref<TrustedScript>, String>&&);

    String src() const;
    ExceptionOr<void> setSrc(Variant<Ref<TrustedScriptURL>, String>&&);

    WEBCORE_EXPORT void setAsync(bool);
    NODELETE WEBCORE_EXPORT bool async() const;

    WEBCORE_EXPORT String crossOrigin() const;

    String referrerPolicyForBindings() const;
    ReferrerPolicy referrerPolicy() const final;

    // ActiveDOMObject
    void ref() const final { HTMLElement::ref(); }
    void deref() const final { HTMLElement::deref(); }

    static bool supports(StringView type) { return type == "classic"_s || type == "module"_s || type == "importmap"_s || type == "speculationrules"_s; }

    String fetchPriorityForBindings() const;
    RequestPriority fetchPriority() const final;

    WEBCORE_EXPORT DOMTokenList& blocking();

private:
    HTMLScriptElement(const QualifiedName&, Document&, bool wasInsertedByParser, bool alreadyStarted);

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) final;
    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) final;
    void postConnectionSteps() final;
    void childrenChanged(const ChildChange&) final;
    void finishParsingChildren() final;
    void removingSteps(RemovalType, ContainerNode&) final;
    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) final;

    void potentiallyBlockRendering() final;
    void unblockRendering() final;
    bool isImplicitlyPotentiallyRenderBlocking() const;

    ExceptionOr<void> setTextContent(ExceptionOr<String>);

    NODELETE bool isURLAttribute(const Attribute&) const final;

    void addSubresourceAttributeURLs(OrderedHashSet<URL>&) const final;

    String sourceAttributeValue() const final;
    AtomString charsetAttributeValue() const final;
    String typeAttributeValue() const final;
    String languageAttributeValue() const final;
    bool hasAsyncAttribute() const final;
    bool hasDeferAttribute() const final;
    bool hasNoModuleAttribute() const final;
    bool hasSourceAttribute() const final;

    void dispatchLoadEvent() final;

    bool isScriptPreventedByAttributes() const final;

    Element& cloneElementWithoutAttributesAndChildren(Document&, CustomElementRegistry*) const final;

    // EventTarget
    void eventListenersDidChange() final;

    using HTMLElement::scriptExecutionContext;

    GCMember<DOMTokenList> m_blockingList; // Traced (visitGCMembers).
    bool m_isRenderBlocking { false };
};

} //namespace
