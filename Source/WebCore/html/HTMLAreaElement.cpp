/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2004, 2005, 2006, 2009, 2011 Apple Inc. All rights reserved.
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
#include "HTMLAreaElement.h"

#include "AffineTransform.h"
#include "ContainerNodeInlines.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementInlines.h"
#include "HTMLImageElement.h"
#include "HTMLMapElement.h"
#include "HTMLParserIdioms.h"
#include "JSHTMLAreaElement.h"
#include "LocalFrame.h"
#include "NodeName.h"
#include "Path.h"
#include "RenderText.h"
#include "RenderView.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLAreaElement);

using namespace HTMLNames;

inline HTMLAreaElement::HTMLAreaElement(const QualifiedName& tagName, Document& document)
    : HTMLAnchorElement(tagName, document)
{
    ASSERT(hasTagName(areaTag));
}

HTMLAreaElement::~HTMLAreaElement() = default;

HTMLAreaElement& HTMLAreaElement::create(const QualifiedName& tagName, Document& document)
{
    return *new HTMLAreaElement(tagName, document);
}

// An image map uses the areas anywhere inside the <map>, including those of nested maps.
static void notifyEnclosingMaps(Node& node)
{
    if (auto* map = dynamicDowncast<HTMLMapElement>(node))
        map->areasChanged();
    for (auto& map : ancestorsOfType<HTMLMapElement>(node))
        map.areasChanged();
}

void HTMLAreaElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    switch (name.nodeName()) {
    case AttributeNames::shapeAttr:
        if (equalLettersIgnoringASCIICase(newValue, "default"_s))
            m_shape.kind = ImageMapAreaShape::Kind::Default;
        else if (equalLettersIgnoringASCIICase(newValue, "circle"_s) || equalLettersIgnoringASCIICase(newValue, "circ"_s))
            m_shape.kind = ImageMapAreaShape::Kind::Circle;
        else if (equalLettersIgnoringASCIICase(newValue, "poly"_s) || equalLettersIgnoringASCIICase(newValue, "polygon"_s))
            m_shape.kind = ImageMapAreaShape::Kind::Poly;
        else
            m_shape.kind = ImageMapAreaShape::Kind::Rect;
        notifyEnclosingMaps(*this);
        break;
    case AttributeNames::coordsAttr:
        m_shape.coords = parseHTMLListOfOfFloatingPointNumberValues(newValue.string());
        notifyEnclosingMaps(*this);
        break;
    case AttributeNames::altAttr:
        // Do nothing.
        break;
    default:
        HTMLAnchorElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
        break;
    }
}

Node::NeedsPostConnectionSteps HTMLAreaElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    auto result = HTMLAnchorElement::insertionSteps(insertionType, parentOfInsertedTree);
    notifyEnclosingMaps(parentOfInsertedTree);
    return result;
}

void HTMLAreaElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    notifyEnclosingMaps(oldParentOfRemovedTree);
    HTMLAnchorElement::removingSteps(removalType, oldParentOfRemovedTree);
}

void HTMLAreaElement::movingSteps(MovingType movingType, ContainerNode& oldParent, Node& subtreeRoot)
{
    HTMLAnchorElement::movingSteps(movingType, oldParent, subtreeRoot);
    notifyEnclosingMaps(oldParent);
    notifyEnclosingMaps(*this);
}

Path HTMLAreaElement::computePath(const RenderElement& renderer) const
{
    // FIXME: This doesn't work correctly with transforms.
    FloatPoint absPos = renderer.localToAbsolute();

    // Default should default to the size of the containing object.
    auto path = m_shape.path(isDefault() ? renderer.absoluteOutlineBounds().size() : LayoutSize { });
    float zoomFactor = renderer.style().usedZoom();
    if (zoomFactor != 1.0f) {
        AffineTransform zoomTransform;
        zoomTransform.scale(zoomFactor);
        path.transform(zoomTransform);
    }

    path.translate(toFloatSize(absPos));
    return path;
}

// FIXME: Use RenderElement* instead of RenderObject* once we upstream iOS's DOMUIKitExtensions.{h, mm}.
LayoutRect HTMLAreaElement::computeRect(const RenderObject* renderer) const
{
    if (!renderer)
        return { };

    if (is<RenderText>(renderer)) {
        ASSERT_NOT_REACHED();
        return { };
    }
    return enclosingLayoutRect(computePath(downcast<RenderElement>(*renderer)).fastBoundingRect());
}

HTMLImageElement* HTMLAreaElement::imageElement() const
{
    if (auto* mapElement = dynamicDowncast<HTMLMapElement>(parentNode()))
        return mapElement->imageElement();
    return nullptr;
}

bool HTMLAreaElement::isKeyboardFocusable(const FocusEventData&) const
{
    return isFocusable();
}
    
bool HTMLAreaElement::isMouseFocusable() const
{
    return isFocusable();
}

bool HTMLAreaElement::isFocusable() const
{
    auto* image = imageElement();
    if (!image || !image->hasFocusableStyle())
        return false;

    return supportsFocus() && tabIndexSetExplicitly().value_or(0) >= 0;
}
    
void HTMLAreaElement::setFocus(bool shouldBeFocused, FocusVisibility visibility)
{
    if (focused() == shouldBeFocused)
        return;

    HTMLAnchorElement::setFocus(shouldBeFocused, visibility);

    if (auto* imageElement = this->imageElement())
        imageElement->invalidateRendererState();
}

Element* HTMLAreaElement::focusAppearanceUpdateTarget()
{
    if (!isFocusable())
        return nullptr;
    return imageElement();
}
    
bool HTMLAreaElement::supportsFocus() const
{
    // If the AREA element was a link, it should support focus.
    // The inherited method is not used because it assumes that a render object must exist 
    // for the element to support focus. AREA elements do not have render objects.
    return isLink();
}

AtomString HTMLAreaElement::target() const
{
    return attributeWithoutSynchronization(targetAttr);
}

}
