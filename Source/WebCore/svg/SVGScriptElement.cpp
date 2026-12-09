/*
 * Copyright (C) 2004, 2005, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2018-2025 Apple Inc. All rights reserved.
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
#include "SVGScriptElement.h"

#include "Document.h"
#include "ElementInlines.h"
#include "Event.h"
#include "EventNames.h"
#include "HTMLParserIdioms.h"
#include "JSSVGScriptElement.h"
#include "ReferrerPolicy.h"
#include "SVGElementTypeHelpers.h"
#include "SVGNames.h"
#include "ScriptElement.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(SVGScriptElement);

static_assert(gcWeakPtrBasesAreValid<SVGScriptElement>());

inline SVGScriptElement::SVGScriptElement(const QualifiedName& tagName, Document& document, bool wasInsertedByParser, bool alreadyStarted)
    : SVGElement(tagName, document, PropertyRegistry::singleton(), TypeFlag::HasDidMoveToNewDocument)
    , SVGURIReference(this)
    , ScriptElement(*this, wasInsertedByParser, alreadyStarted)
{
    ASSERT(hasTagName(SVGNames::scriptTag));
}

SVGScriptElement& SVGScriptElement::create(const QualifiedName& tagName, Document& document, bool wasInsertedByParser, bool alreadyStarted)
{
    GCKeepAliveRef scriptElement = *new SVGScriptElement(tagName, document, wasInsertedByParser, alreadyStarted);
    scriptElement->suspendIfNeeded();
    return scriptElement;
}

void SVGScriptElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (name == SVGNames::asyncAttr)
        handleAsyncAttribute();

    SVGURIReference::parseAttribute(name, newValue);
    SVGElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

bool SVGScriptElement::async() const
{
    return hasAsyncAttribute() || forceAsync();
}

bool SVGScriptElement::hasAsyncAttribute() const
{
    return hasAttributeWithoutSynchronization(SVGNames::asyncAttr);
}

void SVGScriptElement::svgAttributeChanged(const QualifiedName& attrName)
{
    InstanceInvalidationGuard guard(*this);

    if (SVGURIReference::isKnownAttribute(attrName)) {
        if (auto href = this->href(); !href.isEmpty())
            handleSourceAttribute(href);
        return;
    }

    SVGElement::svgAttributeChanged(attrName);
}

Node::NeedsPostConnectionSteps SVGScriptElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    auto result1 = SVGElement::insertionSteps(insertionType, parentOfInsertedTree);
    auto result2 = ScriptElement::insertionSteps(insertionType, parentOfInsertedTree);
    return result1 == NeedsPostConnectionSteps::Yes ? result1 : result2;
}

void SVGScriptElement::postConnectionSteps()
{
    ScriptElement::postConnectionSteps();
}

void SVGScriptElement::childrenChanged(const ChildChange& change)
{
    SVGElement::childrenChanged(change);
    ScriptElement::childrenChanged(change);
}

void SVGScriptElement::finishParsingChildren()
{
    SVGElement::finishParsingChildren();
    ScriptElement::finishParsingChildren();
}

bool SVGScriptElement::isURLAttribute(const Attribute& attribute) const
{
    return SVGURIReference::isKnownAttribute(attribute.name()) || SVGElement::isURLAttribute(attribute);
}

void SVGScriptElement::addSubresourceAttributeURLs(OrderedHashSet<URL>& urls) const
{
    SVGElement::addSubresourceAttributeURLs(urls);

    addSubresourceURL(urls, keepAlive(document())->encodingParseURL(href()));
}
Element& SVGScriptElement::cloneElementWithoutAttributesAndChildren(Document& document, CustomElementRegistry*) const
{
    return SVGScriptElement::create(tagQName(), document, false, alreadyStarted());
}

void SVGScriptElement::dispatchLoadEvent()
{
    // Keep the JS wrapper alive until the end of this method.
    Ref wrapperProtector = makePendingActivity(*this);

    SVGURIReference::dispatchLoadEvent();
}

void SVGScriptElement::dispatchErrorEvent()
{
    setErrorOccurred(true);
    ScriptElement::dispatchErrorEvent();
}

void SVGScriptElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    SVGElement::didMoveToNewDocument(oldDocument, newDocument);
    ScriptElement::didMoveToNewDocument(newDocument);
}

void SVGScriptElement::eventListenersDidChange()
{
    setHasRelevantLoadEventsListener(hasEventListeners(eventNames().errorEvent) || hasEventListeners(eventNames().loadEvent));
}

String SVGScriptElement::crossOrigin() const
{
    return parseCORSSettingsAttribute(attributeWithoutSynchronization(SVGNames::crossoriginAttr));
}

String SVGScriptElement::referrerPolicyForBindings() const
{
    return referrerPolicyToString(referrerPolicy());
}

ReferrerPolicy SVGScriptElement::referrerPolicy() const
{
    return parseReferrerPolicy(attributeWithoutSynchronization(SVGNames::referrerpolicyAttr), ReferrerPolicySource::ReferrerPolicyAttribute).value_or(ReferrerPolicy::EmptyString);
}

}
