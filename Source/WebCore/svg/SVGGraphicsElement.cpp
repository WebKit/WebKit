/*
 * Copyright (C) 2004, 2005, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006 Rob Buis <buis@kde.org>
 * Copyright (C) 2009 Google, Inc. All rights reserved.
 * Copyright (C) 2018 Apple Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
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
#include "SVGGraphicsElement.h"

#include "CSSFunctionValue.h"
#include "CSSPrimitiveValue.h"
#include "CSSTransformListValue.h"
#include "ContainerNodeInlines.h"
#include "ElementData.h"
#include "LegacyRenderSVGPath.h"
#include "LegacyRenderSVGResource.h"
#include "MutableStyleProperties.h"
#include "RenderAncestorIterator.h"
#include "RenderElement.h"
#include "RenderElementStyleInlines.h"
#include "RenderLayer.h"
#include "RenderLayerInlines.h"
#include "RenderLayerSVGAdditionsInlines.h"
#include "RenderObjectDocument.h"
#include "RenderSVGHiddenContainer.h"
#include "RenderSVGPath.h"
#include "RenderSVGResourceContainer.h"
#include "RenderSVGRoot.h"
#include "RenderView.h"
#include "SVGElementTypeHelpers.h"
#include "SVGImageElement.h"
#include "SVGMatrix.h"
#include "SVGNames.h"
#include "SVGPathFromElement.h"
#include "SVGRect.h"
#include "SVGRenderSupport.h"
#include "SVGSVGElement.h"
#include "SVGStringList.h"
#include "SVGTransformComputation.h"
#include "Settings.h"
#include "StylePropertiesInlines.h"
#include "StyleTransformResolver.h"
#include "StyleUpdate.h"
#include "TransformOperationData.h"
#include "TransformState.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGGraphicsElement);

// FIXME: This doesn't match SVGElement::viewportElement() as it has an extra check for
// foreign object.
NODELETE static bool isViewportElement(const SVGElement* element)
{
    if (!element)
        return false;

    return element->hasTagName(SVGNames::svgTag)
        || element->hasTagName(SVGNames::symbolTag)
        || element->hasTagName(SVGNames::foreignObjectTag)
        || is<SVGImageElement>(*element);
}

SVGElement* SVGGraphicsElement::nearestViewportElement(const SVGElement* element)
{
    ASSERT(element);
    for (auto* current = element->parentOrShadowHostElement(); current; current = current->parentOrShadowHostElement()) {
        auto* svgElement = dynamicDowncast<SVGElement>(*current);
        if (isViewportElement(svgElement))
            return svgElement;
    }

    return nullptr;
}

FloatRect SVGGraphicsElement::computeBBox(SVGElement* element, StyleUpdateStrategy styleUpdateStrategy)
{
    ASSERT(element);
    if (styleUpdateStrategy == StyleUpdateStrategy::Allow)
        protect(element->document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, element);

    // FIXME: Eventually we should support getBBox for detached elements.
    CheckedPtr renderer = element->renderer();
    if (!renderer || renderer->isRenderSVGHiddenContainer() || renderer->objectBoundingBoxIsEmpty())
        return FloatRect();

    return renderer->objectBoundingBox();
}

AffineTransform SVGGraphicsElement::computeCTM(SVGElement* element, CTMScope mode, StyleUpdateStrategy styleUpdateStrategy)
{
    ASSERT(element);
    if (styleUpdateStrategy == StyleUpdateStrategy::Allow)
        protect(element->document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, element);

    RefPtr stopAtElement = mode == CTMScope::NearestViewportScope ? nearestViewportElement(element) : nullptr;

    if (element->document().settings().layerBasedSVGEngineEnabled()) {
        // Rudimentary support for operations on "detached" elements.
        CheckedPtr renderer = dynamicDowncast<RenderLayerModelObject>(element->renderer());
        if (!renderer)
            return element->localCoordinateSpaceTransform(mode);

        auto trackingMode { mode == CTMScope::ScreenScope ? TransformState::TrackSVGScreenCTMMatrix : TransformState::TrackSVGCTMMatrix };
        CheckedPtr stopAtRenderer = dynamicDowncast<RenderLayerModelObject>(stopAtElement ? stopAtElement->renderer() : nullptr);
        auto ctm = SVGTransformComputation(*renderer).computeAccumulatedTransform(stopAtRenderer.get(), trackingMode);
        if (mode != CTMScope::ScreenScope)
            return ctm;

        // The accumulated transform is independent of the 'used zoom' of the outermost <svg>.
        // getScreenCTM() must only be independent of the page zoom, so re-apply any CSS 'zoom' contribution (see webkit.org/b/96361).
        CheckedPtr svgRoot = selfOrAncestorOfType<RenderSVGRoot>(*renderer);
        if (!svgRoot)
            return ctm;

        auto cssZoom = svgRoot->style().usedZoom() / svgRoot->frame().pageZoomFactor();
        if (cssZoom == 1)
            return ctm;
        return AffineTransform::makeScale({ cssZoom, cssZoom }).multiply(ctm);
    }

    AffineTransform ctm;

    for (RefPtr<Element> currentElement = element; currentElement; currentElement = currentElement->parentOrShadowHostElement()) {
        RefPtr svgElement = dynamicDowncast<SVGElement>(*currentElement);
        if (!svgElement)
            break;

        ctm = svgElement->localCoordinateSpaceTransform(mode).multiply(ctm);

        // For getCTM() computation, stop at the nearest viewport element
        if (currentElement == stopAtElement)
            break;
    }

    return ctm;
}

SVGGraphicsElement::SVGGraphicsElement(const QualifiedName& tagName, Document& document, const SVGPropertyRegistry& propertyRegistry, OptionSet<TypeFlag> typeFlags)
    : SVGElement(tagName, document, propertyRegistry, typeFlags)
    , SVGTests(this)
    , m_transform(SVGAnimatedTransformList::create(this))
{
    static bool didRegistration = false;
    if (!didRegistration) [[unlikely]] {
        didRegistration = true;
        PropertyRegistry::registerProperty<SVGNames::transformAttr, &SVGGraphicsElement::m_transform>();
    }
}

SVGGraphicsElement::~SVGGraphicsElement() = default;

Ref<SVGMatrix> SVGGraphicsElement::getCTMForBindings()
{
    return SVGMatrix::create(getCTM());
}

AffineTransform SVGGraphicsElement::getCTM(StyleUpdateStrategy styleUpdateStrategy)
{
    return computeCTM(this, CTMScope::NearestViewportScope, styleUpdateStrategy);
}

Ref<SVGMatrix> SVGGraphicsElement::getScreenCTMForBindings()
{
    return SVGMatrix::create(getScreenCTM());
}

AffineTransform SVGGraphicsElement::getScreenCTM(StyleUpdateStrategy styleUpdateStrategy)
{
    return computeCTM(this, CTMScope::ScreenScope, styleUpdateStrategy);
}

AffineTransform SVGGraphicsElement::animatedLocalTransform() const
{
    // LBSE handles transforms via RenderLayer, no need to handle CSS transforms here.
    if (document().settings().layerBasedSVGEngineEnabled()) {
        if (m_supplementalTransform)
            return *m_supplementalTransform * concatenatedTransform();
        return concatenatedTransform();
    }

    AffineTransform matrix;

    CheckedPtr renderer = this->renderer();
    CheckedPtr style = renderer ? &renderer->style() : nullptr;
    bool hasSpecifiedTransform = style && (!style->transform().isNone() || !style->offsetPath().isNone());

    // Honor any of the transform-related CSS properties if set.
    if (hasSpecifiedTransform || (style && (!style->translate().isNone() || !style->scale().isNone() || !style->rotate().isNone()))) {
        // Note: objectBoundingBox is an emptyRect for elements like pattern or clipPath.
        // See the "Object bounding box units" section of http://dev.w3.org/csswg/css3-transforms/
        auto transform = Style::TransformResolver::computeTransform(*style, TransformOperationData(renderer->transformReferenceBoxRect(), renderer.get()));

        // Flatten any 3D transform.
        matrix = transform.toAffineTransform();
    }

    // Elements that don't map the "transform" attribute to the CSS "transform" property, like a nested <svg>, apply it here.
    if (!hasSpecifiedTransform && !mapsTransformAttributeToStyle() && style && !transform().isEmpty()) {
        auto t = Style::TransformResolver::computeTransformOrigin(*style, renderer->transformReferenceBoxRect()).xy();
        matrix.translate(t);
        matrix *= *transform().concatenate();
        matrix.translate(-t.x(), -t.y());
    }

    if (m_supplementalTransform)
        return *m_supplementalTransform * matrix;
    return matrix;
}

AffineTransform* SVGGraphicsElement::ensureSupplementalTransform()
{
    if (!m_supplementalTransform)
        lazyInitialize(m_supplementalTransform, makeUnique<AffineTransform>());
    return m_supplementalTransform.get();
}

void SVGGraphicsElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (name == SVGNames::transformAttr)
        protect(protect(m_transform)->baseVal())->parse(newValue);

    SVGTests::parseAttribute(name, newValue);
    SVGElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

void SVGGraphicsElement::svgAttributeChanged(const QualifiedName& attrName)
{
    if (PropertyRegistry::isKnownAttribute(attrName)) {
        ASSERT(attrName == SVGNames::transformAttr);
        InstanceInvalidationGuard guard(*this);

        invalidateConcatenatedTransformCache();

        if (mapsTransformAttributeToStyle()) {
            invalidatePresentationalHintStyle();
            return;
        }

        if (document().settings().layerBasedSVGEngineEnabled()) {
            updateSVGRendererForElementChange(Style::SVGRendererUpdateType::TransformAttributeOnly);
            return;
        }

        if (CheckedPtr renderer = this->renderer()) {
            renderer->setNeedsTransformUpdate();
            updateSVGRendererForElementChange();
        }
        return;
    }

    SVGElement::svgAttributeChanged(attrName);
    SVGTests::svgAttributeChanged(attrName);
}

Node::NeedsPostConnectionSteps SVGGraphicsElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    if (insertionType.connectedToDocument) {
        RefPtr hintStyle = elementData() ? elementData()->presentationalHintStyle() : nullptr;
        if (!transform().isEmpty() || (hintStyle && hintStyle->hasProperty(CSSPropertyID::Transform)))
            invalidatePresentationalHintStyle();
    }
    return SVGElement::insertionSteps(insertionType, parentOfInsertedTree);
}

void SVGGraphicsElement::collectExtraStyleForPresentationalHints(MutableStyleProperties& style)
{
    if (!mapsTransformAttributeToStyle() || transform().isEmpty())
        return;

    auto px = [](double value) {
        return CSSPrimitiveValue::create(value, CSSUnitType::Px);
    };
    auto deg = [](double value) {
        return CSSPrimitiveValue::create(value, CSSUnitType::Deg);
    };

    CSSValueListBuilder functions;
    for (const auto& item : transform().items()) {
        const auto& value = item->value();
        auto matrix = value.matrix().value();
        switch (value.type()) {
        case SVGTransformValue::SVG_TRANSFORM_UNKNOWN:
            break;
        case SVGTransformValue::SVG_TRANSFORM_MATRIX: {
            CSSValueListBuilder arguments;
            for (double number : { matrix.a(), matrix.b(), matrix.c(), matrix.d(), matrix.e(), matrix.f() })
                arguments.append(CSSPrimitiveValue::create(number));
            functions.append(CSSFunctionValue::create(CSSValueID::Matrix, WTF::move(arguments)));
            break;
        }
        case SVGTransformValue::SVG_TRANSFORM_TRANSLATE:
            functions.append(CSSFunctionValue::create(CSSValueID::Translate, px(matrix.e()), px(matrix.f())));
            break;
        case SVGTransformValue::SVG_TRANSFORM_SCALE:
            functions.append(CSSFunctionValue::create(CSSValueID::Scale, CSSPrimitiveValue::create(matrix.a()), CSSPrimitiveValue::create(matrix.d())));
            break;
        case SVGTransformValue::SVG_TRANSFORM_ROTATE: {
            // CSS rotate() has no center argument, so rotate(a, cx, cy) becomes translate(cx, cy) rotate(a) translate(-cx, -cy).
            auto center = value.rotationCenter();
            bool hasCenter = !center.isZero();
            if (hasCenter)
                functions.append(CSSFunctionValue::create(CSSValueID::Translate, px(center.x()), px(center.y())));
            functions.append(CSSFunctionValue::create(CSSValueID::Rotate, deg(value.angle())));
            if (hasCenter)
                functions.append(CSSFunctionValue::create(CSSValueID::Translate, px(-center.x()), px(-center.y())));
            break;
        }
        case SVGTransformValue::SVG_TRANSFORM_SKEWX:
            functions.append(CSSFunctionValue::create(CSSValueID::SkewX, deg(value.angle())));
            break;
        case SVGTransformValue::SVG_TRANSFORM_SKEWY:
            functions.append(CSSFunctionValue::create(CSSValueID::SkewY, deg(value.angle())));
            break;
        }
    }

    if (functions.isEmpty())
        return;
    addPropertyToPresentationalHintStyle(style, CSSPropertyID::Transform, CSSTransformListValue::create(WTF::move(functions)));
}

Ref<SVGRect> SVGGraphicsElement::getBBoxForBindings()
{
    return SVGRect::create(getBBox());
}

FloatRect SVGGraphicsElement::getBBox(StyleUpdateStrategy styleUpdateStrategy)
{
    return computeBBox(this, styleUpdateStrategy);
}

RenderPtr<RenderElement> SVGGraphicsElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    if (document().settings().layerBasedSVGEngineEnabled())
        return createRenderer<RenderSVGPath>(*this, WTF::move(style));
    return createRenderer<LegacyRenderSVGPath>(*this, WTF::move(style));
}

void SVGGraphicsElement::didAttachRenderers()
{
    if (document().settings().layerBasedSVGEngineEnabled()) {
        if (auto* svgRenderer = dynamicDowncast<RenderLayerModelObject>(renderer()); svgRenderer && selfOrAncestorOfType<RenderSVGHiddenContainer>(*svgRenderer)) {
            if (auto* layer = svgRenderer->layer())
                layer->dirtyVisibleContentStatus();
        }
    }
}

Path SVGGraphicsElement::toClipPath()
{
    RELEASE_ASSERT(!document().settings().layerBasedSVGEngineEnabled());

    Path path = pathFromGraphicsElement(*this);
    // FIXME: How do we know the element has done a layout?
    path.transform(animatedLocalTransform());
    return path;
}

void SVGGraphicsElement::invalidateResourceImageBuffersIfNeeded()
{
    if (!document().settings().layerBasedSVGEngineEnabled())
        return;
    if (CheckedPtr svgRenderer = dynamicDowncast<RenderLayerModelObject>(renderer())) {
        CheckedPtr layer = svgRenderer->enclosingLayer();
        if (!layer)
            return;
        if (CheckedPtr container = dynamicDowncast<RenderSVGResourceContainer>(layer->enclosingHiddenOrResourceContainerForSVG()))
            container->invalidateCache();
    }
}

}
