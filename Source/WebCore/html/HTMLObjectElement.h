/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2004-2017 Apple Inc. All rights reserved.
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

#include <WebCore/FormListedElement.h>
#include <WebCore/HTMLPlugInElement.h>

namespace WebCore {

class HTMLFormElement;

class HTMLObjectElement final : public HTMLPlugInElement, public FormListedElement {
    WEBCORE_MAKE_NODE_ALLOCATED(HTMLObjectElement);
public:
    USING_CAN_MAKE_WEAKPTR(HTMLPlugInElement);
    // Weak pointer factories besides EventTarget's, cleared when a GC finds the node dead (phase3-spec §7.4).
    using GCWeakPtrBases = GCWeakPtrBaseList<FormListedElement>;

    static HTMLObjectElement& create(const QualifiedName&, Document&);

    NODELETE bool hasFallbackContent() const;
    bool useFallbackContent() const final { return m_useFallbackContent; }
    void renderFallbackContent();

    bool willValidate() const final { return false; }

    // Implementation of constraint validation API.
    // Note that the object elements are always barred from constraint validation.
    static bool checkValidity() { return true; }
    static bool reportValidity() { return true; }

    using HTMLPlugInElement::ref;
    using HTMLPlugInElement::deref;

private:
    HTMLObjectElement(const QualifiedName&, Document&);
    ~HTMLObjectElement();

    int defaultTabIndex() const final;

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) final;
    bool hasPresentationalHintsForAttribute(const QualifiedName&) const final;
    void collectPresentationalHintsForAttribute(const QualifiedName&, const AtomString&, MutableStyleProperties&) final;

    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) final;
    void postConnectionSteps() final;
    void removingSteps(RemovalType, ContainerNode&) final;

    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) final;

    void childrenChanged(const ChildChange&) final;

    NODELETE bool isURLAttribute(const Attribute&) const final;
    String imageSourceURL() const final;

    void addSubresourceAttributeURLs(OrderedHashSet<URL>&) const final;

    void updateWidget(CreatePlugins) final;

    // FIXME: Better share code between <object> and <embed>.
    void parametersForPlugin(Vector<AtomString>& paramNames, Vector<AtomString>& paramValues);

    void refFormAssociatedElement() const final { ref(); }
    void derefFormAssociatedElement() const final { deref(); }

    NODELETE FormAssociatedElement* asFormAssociatedElement() final { return this; }
    NODELETE FormListedElement* asFormListedElement() final { return this; }
    NODELETE ValidatedFormListedElement* asValidatedFormListedElement() final { return nullptr; }

    // These functions can be called concurrently for ValidityState.
    HTMLObjectElement& asHTMLElement() final { return *this; }
    const HTMLObjectElement& asHTMLElement() const final { return *this; }

    NODELETE bool isFormListedElement() const final { return true; }
    NODELETE bool isValidatedFormListedElement() const final { return false; }

    NODELETE bool isEnumeratable() const final { return true; }

    bool canContainRangeEndPoint() const final;

    bool m_useFallbackContent { false };
};

} // namespace WebCore
