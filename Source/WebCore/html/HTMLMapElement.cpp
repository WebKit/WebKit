/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2004, 2005, 2006, 2007, 2010 Apple Inc. All rights reserved.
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
#include "HTMLMapElement.h"

#include "Attribute.h"
#include "Document.h"
#include "ElementInlines.h"
#include "GenericCachedHTMLCollection.h"
#include "HTMLAreaElement.h"
#include "HTMLImageElement.h"
#include "ImageMap.h"
#include "IntSize.h"
#include "JSHTMLMapElement.h"
#include "NodeRareData.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLMapElement);

using namespace HTMLNames;

HTMLMapElement::HTMLMapElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document)
{
    ASSERT(hasTagName(mapTag));
}

HTMLMapElement& HTMLMapElement::create(Document& document)
{
    return *new HTMLMapElement(mapTag, document);
}

HTMLMapElement& HTMLMapElement::create(const QualifiedName& tagName, Document& document)
{
    return *new HTMLMapElement(tagName, document);
}

HTMLMapElement::~HTMLMapElement() = default;

void HTMLMapElement::areasChanged()
{
    m_imageMap = nullptr;

    // Image renderers keep a reference to the image map.
    if (!isInTreeScope())
        return;
    treeScope().invalidateRendererStateOfImagesUsingMap(m_name, m_registeredId);
}

ImageMap& HTMLMapElement::imageMap()
{
    if (!m_imageMap)
        m_imageMap = createImageMap();
    return *m_imageMap;
}

Ref<ImageMap> HTMLMapElement::createImageMap()
{
    Vector<ImageMap::Area> areas;
    for (auto& area : descendantsOfType<HTMLAreaElement>(*this))
        areas.append({ area, ImageMapAreaShape { area.shape() } });
    return ImageMap::create(WTF::move(areas));
}

HTMLImageElement* HTMLMapElement::imageElement()
{
    if (m_name.isEmpty())
        return nullptr;
    return treeScope().imageElementByUsemap(m_name);
}

void HTMLMapElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    HTMLElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);

    if (name == HTMLNames::idAttr || name == HTMLNames::nameAttr) {
        auto oldMapName = m_name;

        if (name == HTMLNames::nameAttr) {
            AtomString mapName = newValue;
            if (mapName[0] == '#')
                mapName = StringView(mapName).substring(1).toAtomString();
            m_name = WTF::move(mapName);
        }

        auto newId = getIdAttribute();
        if (oldMapName == m_name && m_registeredId == newId)
            return;

        if (isInTreeScope()) {
            treeScope().removeImageMap(*this, oldMapName, m_registeredId);
            m_registeredId = newId;
            treeScope().addImageMap(*this, m_name, m_registeredId);
        } else
            m_registeredId = newId;
    }
}

HTMLCollection& HTMLMapElement::areas()
{
    return ensureRareData().ensureNodeLists().addCachedCollection<HTMLMapAreasCollection>(*this);
}

Node::NeedsPostConnectionSteps HTMLMapElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    Node::NeedsPostConnectionSteps request = HTMLElement::insertionSteps(insertionType, parentOfInsertedTree);
    if (insertionType.treeScopeChanged) {
        m_registeredId = getIdAttribute();
        treeScope().addImageMap(*this, m_name, m_registeredId);
    }
    return request;
}

void HTMLMapElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    if (removalType.treeScopeChanged)
        oldParentOfRemovedTree.treeScope().removeImageMap(*this, m_name, m_registeredId);
    HTMLElement::removingSteps(removalType, oldParentOfRemovedTree);
}

void HTMLMapElement::movingSteps(MovingType movingType, ContainerNode& oldParent, Node& subtreeRoot)
{
    HTMLElement::movingSteps(movingType, oldParent, subtreeRoot);
    if (movingType.didRemoveFromOldTreeScope)
        oldParent.treeScope().removeImageMap(*this, m_name, m_registeredId);
    if (movingType.didInsertIntoNewTreeScope) {
        m_registeredId = getIdAttribute();
        treeScope().addImageMap(*this, m_name, m_registeredId);
    }
}

}
