/*
 * Copyright (C) 2007 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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
#include "RenderSVGTextPath.h"

#include "ContainerNodeInlines.h"
#include "FloatQuad.h"
#include "LegacyRenderSVGResource.h"
#include "RenderBlock.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderLayer.h"
#include "RenderObjectInlines.h"
#include "RenderSVGInlineInlines.h"
#include "RenderSVGShape.h"
#include "SVGElementTypeHelpers.h"
#include "SVGGeometryElement.h"
#include "SVGNames.h"
#include "SVGPathElement.h"
#include "SVGPathFromElement.h"
#include "SVGTextPathElement.h"
#include "Settings.h"
#include "StyleTransformResolver.h"
#include "TransformationMatrix.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGTextPath);

RenderSVGTextPath::RenderSVGTextPath(SVGTextPathElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderSVGInline(Type::SVGTextPath, element, WTF::move(style))
{
    ASSERT(isRenderSVGTextPath());
}

RenderSVGTextPath::~RenderSVGTextPath() = default;

SVGTextPathElement& RenderSVGTextPath::textPathElement() const
{
    return downcast<SVGTextPathElement>(RenderSVGInline::graphicsElement());
}

RefPtr<SVGGeometryElement> RenderSVGTextPath::targetElement() const
{
    auto target = SVGURIReference::targetElementFromIRIString(textPathElement().href(), protect(textPathElement().treeScopeForSVGReferences()));
    return dynamicDowncast<SVGGeometryElement>(WTF::move(target.element));
}

bool RenderSVGTextPath::usesPathAttribute() const
{
    // Spec: 'href' is used only when the 'path' attribute produced no path segments at all.
    // https://w3c.github.io/svgwg/svg2-draft/text.html#TextPathElementPathAttribute
    return !protect(textPathElement())->byteStreamForPathAttribute().isEmpty();
}

Path RenderSVGTextPath::layoutPath() const
{
    // Inline path data is already in the <text> element's user space, so unlike the
    // referenced-element case below it takes no supplemental transform.
    if (usesPathAttribute())
        return protect(textPathElement())->pathForPathAttribute();

    RefPtr element = targetElement();
    if (!is<SVGGeometryElement>(element))
        return { };

    auto path = pathFromGraphicsElement(*element);

    // Spec:  The transform attribute on the referenced 'path' element represents a
    // supplemental transformation relative to the current user coordinate system for
    // the current 'text' element, including any adjustments to the current user coordinate
    // system due to a possible transform attribute on the current 'text' element.
    // http://www.w3.org/TR/SVG/text.html#TextPathElement
    if (CheckedPtr shapeRenderer = dynamicDowncast<RenderSVGShape>(element->renderer())) {
        if (auto transform = shapeRenderer->computeUserSpaceTransform(); !transform.isIdentity())
            path.transform(transform);
        return path;
    }

    path.transform(element->animatedLocalTransform());
    return path;
}

void RenderSVGTextPath::markReferencingTextPathsForLayout(const RenderElement& shapeRenderer)
{
    RefPtr element = dynamicDowncast<SVGGeometryElement>(shapeRenderer.element());
    if (!element)
        return;

    for (Ref referencingElement : element->referencingElements()) {
        if (!is<SVGTextPathElement>(referencingElement))
            continue;
        CheckedPtr textPathRenderer = referencingElement->renderer();
        if (!textPathRenderer)
            continue;
        if (textPathRenderer->pageSettings().layerBasedSVGEngineEnabled)
            textPathRenderer->setNeedsLayout();
        else
            LegacyRenderSVGResource::markForLayoutAndParentResourceInvalidation(*textPathRenderer);
    }
}

const SVGLengthValue& RenderSVGTextPath::startOffset() const
{
    return textPathElement().startOffset();
}

bool RenderSVGTextPath::isLayoutPathReversed() const
{
    return protect(textPathElement())->side() == SVGTextPathSideRight;
}

}
