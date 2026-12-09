/*
 * Copyright (C) 2004, 2005 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006 Rob Buis <buis@kde.org>
 * Copyright (C) 2009 Google, Inc.
 * Copyright (c) 2020, 2021, 2022 Igalia S.L.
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
#include "RenderSVGTransformableContainer.h"

#include "RenderSVGModelObjectInlines.h"
#include "SVGContainerLayout.h"
#include "SVGElementTypeHelpers.h"
#include "SVGGElement.h"
#include "SVGGraphicsElement.h"
#include "SVGUseElement.h"
#include <wtf/TZoneMallocInlines.h>
#include "RenderObjectNode.h"

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGTransformableContainer);

RenderSVGTransformableContainer::RenderSVGTransformableContainer(SVGGraphicsElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderSVGContainer(Type::SVGTransformableContainer, element, WTF::move(style))
{
    ASSERT(isRenderSVGTransformableContainer());
}

RenderSVGTransformableContainer::~RenderSVGTransformableContainer() = default;

SVGGraphicsElement& RenderSVGTransformableContainer::graphicsElement() const
{
    return downcast<SVGGraphicsElement>(RenderSVGContainer::element());
}

NODELETE inline SVGUseElement* associatedUseElement(SVGGraphicsElement& element)
{
    // If we're either the renderer for a <use> element, or for any <g> element inside the shadow
    // tree, that was created during the use/symbol/svg expansion in SVGUseElement. These containers
    // need to respect the translations induced by their corresponding use elements x/y attributes.
    if (auto* useElement = dynamicDowncast<SVGUseElement>(element))
        return useElement;

    if (element.isInShadowTree() && is<SVGGElement>(element)) {
        if (auto* useElement = dynamicDowncast<SVGUseElement>(element.correspondingElement()))
            return useElement;
    }

    return nullptr;
}

FloatSize RenderSVGTransformableContainer::additionalContainerTranslation() const
{
    GCKeepAliveRef graphicsElement = this->graphicsElement();
    if (GCKeepAlivePtr useElement = associatedUseElement(graphicsElement)) {
        SVGLengthContext lengthContext(graphicsElement.ptr());
        return { useElement->x().value(lengthContext), useElement->y().value(lengthContext) };
    }

    return { };
}

bool RenderSVGTransformableContainer::needsHasSVGTransformFlags() const
{
    auto& graphicsElement = this->graphicsElement();
    return graphicsElement.hasTransformRelatedAttributes() || associatedUseElement(graphicsElement);
}

void RenderSVGTransformableContainer::updateSupplementalTransform()
{
    m_supplementalTransform = AffineTransform::makeTranslation(additionalContainerTranslation());
}

void RenderSVGTransformableContainer::applyTransform(TransformationMatrix& transform, const Style::ComputedStyle& style, const FloatRect& boundingBox, OptionSet<Style::TransformResolverOption> options) const
{
    auto postTransform = m_supplementalTransform.isIdentity() ? std::nullopt : std::make_optional(m_supplementalTransform);
    applySVGTransform(transform, graphicsElement(), style, boundingBox, std::nullopt, postTransform, options);
}

}
