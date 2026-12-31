/*
 * Copyright (C) 2004, 2005, 2006, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (C) 2018-2019 Apple Inc. All rights reserved.
 * Copyright (C) 2023 Igalia S.L.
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
#include "SVGGradientElement.h"

#include "AffineTransform.h"
#include "ContainerNodeInlines.h"
#include "ElementChildIteratorInlines.h"
#include "ElementInlines.h"
#include "GradientAttributes.h"
#include "LegacyRenderSVGResourceLinearGradient.h"
#include "LegacyRenderSVGResourceRadialGradient.h"
#include "NodeName.h"
#include "RenderElementStyleInlines.h"
#include "RenderSVGResourceGradient.h"
#include "SVGElementTypeHelpers.h"
#include "SVGStopElement.h"
#include "Settings.h"
#include "StyleResolver.h"
#include "StyleTransformResolver.h"
#include "TransformOperationData.h"
#include "TransformationMatrix.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGGradientElement);

SVGGradientElement::SVGGradientElement(const QualifiedName& tagName, Document& document, const SVGPropertyRegistry& propertyRegistry)
    : SVGElement(tagName, document, propertyRegistry)
    , SVGURIReference(this)
{
    static bool didRegistration = false;
    if (!didRegistration) [[unlikely]] {
        didRegistration = true;
        PropertyRegistry::registerProperty<SVGNames::spreadMethodAttr, SVGSpreadMethodType, &SVGGradientElement::m_spreadMethod>();
        PropertyRegistry::registerProperty<SVGNames::gradientUnitsAttr, SVGUnitTypes::SVGUnitType, &SVGGradientElement::m_gradientUnits>();
        PropertyRegistry::registerProperty<SVGNames::gradientTransformAttr, &SVGGradientElement::m_gradientTransform>();
    }
}

void SVGGradientElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    switch (name.nodeName()) {
    case AttributeNames::gradientUnitsAttr:
        protect(m_gradientUnits)->parseBaseVal<SVGUnitTypes::SVGUnitType>(*this, newValue);
        break;
    case AttributeNames::gradientTransformAttr:
        protect(protect(m_gradientTransform)->baseVal())->parse(newValue);
        break;
    case AttributeNames::spreadMethodAttr:
        protect(m_spreadMethod)->parseBaseVal<SVGSpreadMethodType>(*this, newValue);
        break;
    default:
        break;
    }

    SVGURIReference::parseAttribute(name, newValue);
    SVGElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

void SVGGradientElement::invalidateGradientResource()
{
    if (document().settings().layerBasedSVGEngineEnabled()) {
        if (CheckedPtr gradientRenderer = dynamicDowncast<RenderSVGResourceGradient>(renderer()))
            gradientRenderer->invalidateGradient();
        return;
    }

    updateSVGRendererForElementChange();
}

void SVGGradientElement::svgAttributeChanged(const QualifiedName& attrName)
{
    if (PropertyRegistry::isKnownAttribute(attrName) || SVGURIReference::isKnownAttribute(attrName)) {
        InstanceInvalidationGuard guard(*this);
        invalidateGradientResource();
        return;
    }

    SVGElement::svgAttributeChanged(attrName);
}
    
void SVGGradientElement::childrenChanged(const ChildChange& change)
{
    SVGElement::childrenChanged(change);
    if (change.source == ChildChange::Source::Parser)
        return;

    invalidateGradientResource();
}

GradientColorStops SVGGradientElement::buildStops()
{
    GradientColorStops stops;
    float previousOffset = 0.0f;
    for (Ref stop : childrenOfType<SVGStopElement>(*this)) {
        auto monotonicallyIncreasingOffset = std::clamp(stop->offset(), previousOffset, 1.0f);
        previousOffset = monotonicallyIncreasingOffset;
        stops.addColorStop({ monotonicallyIncreasingOffset, stop->stopColorIncludingOpacity() });
    }
    return stops;
}

void SVGGradientElement::collectCommonGradientAttributes(GradientAttributes& attributes)
{
    if (!attributes.hasSpreadMethod() && hasAttribute(SVGNames::spreadMethodAttr))
        attributes.setSpreadMethod(spreadMethod());

    if (!attributes.hasGradientUnits() && hasAttribute(SVGNames::gradientUnitsAttr))
        attributes.setGradientUnits(gradientUnits());

    if (!attributes.hasGradientTransform()) {
        if (auto transform = usedGradientTransform())
            attributes.setGradientTransform(*transform);
    }

    if (!attributes.hasStops())
        attributes.setStops(buildStops());
}

// gradientTransform is a presentation attribute for the transform property.
// https://w3c.github.io/svgwg/svg2-draft/styling.html#PresentationAttributes
std::optional<AffineTransform> SVGGradientElement::usedGradientTransform() const
{
    if (CheckedPtr renderer = this->renderer()) {
        CheckedRef style = renderer->style();
        if (Style::TransformResolver::affectsTransform(style))
            return Style::TransformResolver::computeTransform(style, TransformOperationData(renderer->transformReferenceBoxRect(style), renderer.get())).toAffineTransform();
    }
    return gradientTransform().concatenate();
}

}
