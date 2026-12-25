/*
 * Copyright (C) 2004, 2005, 2006, 2019 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007, 2008, 2010 Rob Buis <buis@kde.org>
 * Copyright (C) 2007-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2015-2022 Google Inc. All rights reserved.
 * Copyright (C) 2014 Adobe Systems Incorporated. All rights reserved.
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
#include "SVGSVGElement.h"

#include "CSSFunctionValue.h"
#include "CSSPrimitiveValue.h"
#include "CSSTransformListValue.h"
#include "ContainerNodeInlines.h"
#include "DOMMatrix2DInit.h"
#include "DOMWrapperWorld.h"
#include "DocumentPage.h"
#include "ElementIterator.h"
#include "EventNames.h"
#include "FrameSelection.h"
#include "LegacyRenderSVGResource.h"
#include "LegacyRenderSVGRoot.h"
#include "LegacyRenderSVGViewportContainer.h"
#include "LocalFrame.h"
#include "MutableStyleProperties.h"
#include "NaturalDimensions.h"
#include "NodeName.h"
#include "RenderBoxInlines.h"
#include "RenderObjectInlines.h"
#include "RenderReplaced.h"
#include "RenderSVGRoot.h"
#include "RenderSVGViewportContainer.h"
#include "RenderView.h"
#include "SMILTimeContainer.h"
#include "SVGAngle.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementTypeHelpers.h"
#include "SVGFragmentIdentifier.h"
#include "SVGFragmentIdentifierCandidates.h"
#include "SVGImage.h"
#include "SVGLength.h"
#include "SVGMatrix.h"
#include "SVGNumber.h"
#include "SVGParsingError.h"
#include "SVGPoint.h"
#include "SVGRect.h"
#include "SVGTransform.h"
#include "SVGViewElement.h"
#include "SVGViewSpec.h"
#include "Settings.h"
#include "StaticNodeList.h"
#include "TransformState.h"
#include "TreeScopeInlines.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGSVGElement);

inline SVGSVGElement::SVGSVGElement(const QualifiedName& tagName, Document& document)
    : SVGGraphicsElement(tagName, document, PropertyRegistry::singleton(), TypeFlag::HasDidMoveToNewDocument)
    , SVGFitToViewBox(this)
    , m_timeContainer(SMILTimeContainer::create(*this))
{
    ASSERT(hasTagName(SVGNames::svgTag));
    document.registerForDocumentSuspensionCallbacks(*this);

    static bool didRegistration = false;
    if (!didRegistration) [[unlikely]] {
        didRegistration = true;
        PropertyRegistry::registerProperty<SVGNames::xAttr, &SVGSVGElement::m_x>(SVGLengthMode::Width);
        PropertyRegistry::registerProperty<SVGNames::yAttr, &SVGSVGElement::m_y>(SVGLengthMode::Height);
        PropertyRegistry::registerProperty<SVGNames::widthAttr, &SVGSVGElement::m_width>(SVGLengthMode::Width, SVGLengthNegativeValuesMode::Forbid, "100%"_s);
        PropertyRegistry::registerProperty<SVGNames::heightAttr, &SVGSVGElement::m_height>(SVGLengthMode::Height, SVGLengthNegativeValuesMode::Forbid, "100%"_s);
    }
}

Ref<SVGSVGElement> SVGSVGElement::create(const QualifiedName& tagName, Document& document)
{
    return adoptRef(*new SVGSVGElement(tagName, document));
}

Ref<SVGSVGElement> SVGSVGElement::create(Document& document)
{
    return create(SVGNames::svgTag, document);
}

SVGSVGElement::~SVGSVGElement()
{
    if (RefPtr viewSpec = m_viewSpec)
        viewSpec->resetContextElement();
    Ref<Document> document = this->document();
    document->unregisterForDocumentSuspensionCallbacks(*this);
    protect(document->svgExtensions())->removeTimeContainer(*this);
}

void SVGSVGElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    oldDocument.unregisterForDocumentSuspensionCallbacks(*this);
    protect(document())->registerForDocumentSuspensionCallbacks(*this);
    SVGGraphicsElement::didMoveToNewDocument(oldDocument, newDocument);
}

SVGViewSpec& SVGSVGElement::currentView()
{
    if (!m_viewSpec)
        lazyInitialize(m_viewSpec, SVGViewSpec::create(*this));
    return *m_viewSpec;
}

RefPtr<LocalFrame> SVGSVGElement::frameForCurrentScale() const
{
    // The behavior of currentScale() is undefined when we're dealing with non-standalone SVG documents.
    // If the document is embedded, the scaling is handled by the host renderer.
    if (!isConnected() || !isOutermostSVGSVGElement() || document().documentElement() != this)
        return nullptr;
    RefPtr frame = document().frame();
    return frame && frame->isMainFrame() ? frame : nullptr;
}

float SVGSVGElement::currentScale() const
{
    // Only an outermost svg element has a currentScale (SVG 2, "Interface SVGSVGElement").
    if (!isOutermostSVGSVGElement())
        return 1;
    if (RefPtr frame = frameForCurrentScale())
        return frame->pageZoomFactor();
    return m_currentScale;
}

void SVGSVGElement::setCurrentScale(float scale)
{
    ASSERT(std::isfinite(scale));
    if (!isOutermostSVGSVGElement())
        return;
    if (RefPtr frame = frameForCurrentScale()) {
        frame->setPageZoomFactor(scale);
        return;
    }
    m_currentScale = scale;
}

void SVGSVGElement::setCurrentTranslate(const FloatPoint& translation)
{
    if (m_currentTranslate->value() == translation)
        return;
    m_currentTranslate->setValue(translation);
    updateCurrentTranslate();
}

void SVGSVGElement::updateCurrentTranslate()
{
    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return;

    if (document().settings().layerBasedSVGEngineEnabled()) {
        if (CheckedPtr svgRoot = dynamicDowncast<RenderSVGRoot>(*renderer)) {
            ASSERT(svgRoot->viewportContainer());
            protect(svgRoot->viewportContainer())->updateHasSVGTransformFlags();
        }

        // TODO: [LBSE] Avoid relayout upon transform changes (not possible in legacy, but should be in LBSE).
        updateSVGRendererForElementChange();
        return;
    }

    updateSVGRendererForElementChange();
}

void SVGSVGElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (!SVGGraphicsElement::nearestViewportElement(this) && isConnected()) {
        // For these events, the outermost <svg> element works like a <body> element does,
        // setting certain event handlers directly on the window object.
        switch (name.nodeName()) {
        case AttributeNames::onunloadAttr:
            protect(document())->setWindowAttributeEventListener(eventNames().unloadEvent, name, newValue, mainThreadNormalWorldSingleton());
            return;
        case AttributeNames::onresizeAttr:
            protect(document())->setWindowAttributeEventListener(eventNames().resizeEvent, name, newValue, mainThreadNormalWorldSingleton());
            return;
        case AttributeNames::onscrollAttr:
            protect(document())->setWindowAttributeEventListener(eventNames().scrollEvent, name, newValue, mainThreadNormalWorldSingleton());
            return;
        case AttributeNames::onzoomAttr:
            protect(document())->setWindowAttributeEventListener(eventNames().zoomEvent, name, newValue, mainThreadNormalWorldSingleton());
            return;
        case AttributeNames::onabortAttr:
            protect(document())->setWindowAttributeEventListener(eventNames().abortEvent, name, newValue, mainThreadNormalWorldSingleton());
            return;
        case AttributeNames::onerrorAttr:
            protect(document())->setWindowAttributeEventListener(eventNames().errorEvent, name, newValue, mainThreadNormalWorldSingleton());
            return;
        default:
            break;
        }
    }

    auto parseError = SVGParsingError::None;

    switch (name.nodeName()) {
    case AttributeNames::xAttr:
        Ref { m_x }->setBaseValInternal(SVGLengthValue::construct(SVGLengthMode::Width, newValue, parseError));
        break;
    case AttributeNames::yAttr:
        Ref { m_y }->setBaseValInternal(SVGLengthValue::construct(SVGLengthMode::Height, newValue, parseError));
        break;
    case AttributeNames::widthAttr:
        Ref { m_width }->setBaseValInternal(SVGLengthValue::construct(SVGLengthMode::Width, newValue, parseError, SVGLengthNegativeValuesMode::Forbid, "100%"_s));
        break;
    case AttributeNames::heightAttr:
        Ref { m_height }->setBaseValInternal(SVGLengthValue::construct(SVGLengthMode::Height, newValue, parseError, SVGLengthNegativeValuesMode::Forbid, "100%"_s));
        break;
    default:
        break;
    }
    reportAttributeParsingError(parseError, name, newValue);

    SVGFitToViewBox::parseAttribute(name, newValue);
    SVGZoomAndPan::parseAttribute(*this, name, newValue);
    SVGGraphicsElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

void SVGSVGElement::svgAttributeChanged(const QualifiedName& attrName)
{
    if (attrName == SVGNames::transformAttr && isOutermostSVGSVGElement()) {
        InstanceInvalidationGuard guard(*this);
        invalidateConcatenatedTransformCache();
        invalidatePresentationalHintStyle();
        return;
    }

    auto isEmbeddedThroughFrameContainingSVGDocument = [](const RenderElement& renderer) -> bool {
        if (CheckedPtr svgRoot = dynamicDowncast<LegacyRenderSVGRoot>(renderer))
            return svgRoot->isEmbeddedThroughFrameContainingSVGDocument();

        if (CheckedPtr svgRoot = dynamicDowncast<RenderSVGRoot>(renderer))
            return svgRoot->isEmbeddedThroughFrameContainingSVGDocument();

        return false;
    };

    if (PropertyRegistry::isKnownAttribute(attrName)) {
        InstanceInvalidationGuard guard(*this);
        invalidatePresentationalHintStyle();

        if (attrName == SVGNames::widthAttr || attrName == SVGNames::heightAttr) {
            // FIXME: try to get rid of this custom handling of embedded SVG invalidation, maybe through abstraction.
            if (CheckedPtr renderer = this->renderer()) {
                if (isEmbeddedThroughFrameContainingSVGDocument(*renderer)) {
                    protect(renderer->view())->setNeedsLayout(MarkingBehavior::OnlyThis);
                    if (RefPtr frame = document().frame()) {
                        if (CheckedPtr ownerRenderer = frame->ownerRenderer())
                            ownerRenderer->setNeedsLayoutAndInvalidateContentLogicalWidths();
                    }
                }
            }
        }
        invalidateResourceImageBuffersIfNeeded();
        updateSVGRendererForElementChange();
        return;
    }

    if (SVGFitToViewBox::isKnownAttribute(attrName)) {
        if (document().settings().layerBasedSVGEngineEnabled()) {
            if (CheckedPtr svgRoot = dynamicDowncast<RenderSVGRoot>(renderer())) {
                ASSERT(svgRoot->viewportContainer());
                protect(svgRoot->viewportContainer())->updateHasSVGTransformFlags();
                svgRoot->setNeedsLayoutIfNeededAfterIntrinsicSizeChange();
            } else if (CheckedPtr viewportContainer = dynamicDowncast<RenderSVGViewportContainer>(renderer()))
                viewportContainer->updateHasSVGTransformFlags();

            // TODO: [LBSE] Avoid relayout upon transform changes (not possible in legacy, but should be in LBSE).
            updateSVGRendererForElementChange();
        } else {
            if (CheckedPtr renderer = this->renderer()) {
                renderer->setNeedsTransformUpdate();
                if (CheckedPtr svgRoot = dynamicDowncast<LegacyRenderSVGRoot>(*renderer))
                    svgRoot->setNeedsLayoutIfNeededAfterIntrinsicSizeChange();
            }

            invalidateResourceImageBuffersIfNeeded();
            updateSVGRendererForElementChange();
        }

        // FIXME: try to get rid of this custom handling of embedded SVG invalidation, maybe through abstraction.
        if (CheckedPtr renderer = this->renderer()) {
            if (isEmbeddedThroughFrameContainingSVGDocument(*renderer)) {
                if (RefPtr frame = document().frame()) {
                    if (CheckedPtr ownerRenderer = frame->ownerRenderer())
                        ownerRenderer->setNeedsLayoutAndInvalidateContentLogicalWidths();
                }
            }
        }
        return;
    }

    SVGGraphicsElement::svgAttributeChanged(attrName);
}

void SVGSVGElement::collectExtraStyleForPresentationalHints(MutableStyleProperties& style)
{
    SVGGraphicsElement::collectExtraStyleForPresentationalHints(style);

    if (!isOutermostSVGSVGElement() || transform().isEmpty())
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

Ref<NodeList> SVGSVGElement::collectIntersectionOrEnclosureList(SVGRect& rect, SVGElement* referenceElement, bool (*checkFunction)(SVGElement&, SVGRect&))
{
    Vector<Ref<Element>> elements;
    for (Ref element : descendantsOfType<SVGElement>(referenceElement ? *referenceElement : *this)) {
        if (checkFunction(element, rect))
            elements.append(WTF::move(element));
    }
    return StaticElementList::create(WTF::move(elements));
}

static bool checkIntersectionWithoutUpdatingLayout(SVGElement& element, SVGRect& rect)
{
    if (element.document().settings().layerBasedSVGEngineEnabled())
        return RenderSVGModelObject::checkIntersection(protect(element.renderer()).get(), rect.value());
    return LegacyRenderSVGModelObject::checkIntersection(protect(element.renderer()).get(), rect.value());
}
    
static bool checkEnclosureWithoutUpdatingLayout(SVGElement& element, SVGRect& rect)
{
    if (element.document().settings().layerBasedSVGEngineEnabled())
        return RenderSVGModelObject::checkEnclosure(protect(element.renderer()).get(), rect.value());
    return LegacyRenderSVGModelObject::checkEnclosure(protect(element.renderer()).get(), rect.value());
}

Ref<NodeList> SVGSVGElement::getIntersectionList(SVGRect& rect, SVGElement* referenceElement)
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);
    return collectIntersectionOrEnclosureList(rect, referenceElement, checkIntersectionWithoutUpdatingLayout);
}

Ref<NodeList> SVGSVGElement::getEnclosureList(SVGRect& rect, SVGElement* referenceElement)
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);
    return collectIntersectionOrEnclosureList(rect, referenceElement, checkEnclosureWithoutUpdatingLayout);
}

bool SVGSVGElement::checkIntersection(Ref<SVGElement>&& elementMoveIn, SVGRect& rect)
{
    const Ref element = WTF::move(elementMoveIn);
    protect(element->document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, element.ptr());
    return checkIntersectionWithoutUpdatingLayout(element, rect);
}

bool SVGSVGElement::checkEnclosure(Ref<SVGElement>&& elementMoveIn, SVGRect& rect)
{
    const Ref element = WTF::move(elementMoveIn);
    protect(element->document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, element.ptr());
    return checkEnclosureWithoutUpdatingLayout(element, rect);
}

void SVGSVGElement::deselectAll()
{
    if (RefPtr frame = document().frame())
        protect(frame->selection())->clear();
}

Ref<SVGNumber> SVGSVGElement::createSVGNumber()
{
    return SVGNumber::create();
}

Ref<SVGLength> SVGSVGElement::createSVGLength()
{
    return SVGLength::create();
}

Ref<SVGAngle> SVGSVGElement::createSVGAngle()
{
    return SVGAngle::create();
}

Ref<SVGPoint> SVGSVGElement::createSVGPoint()
{
    return SVGPoint::create();
}

Ref<SVGMatrix> SVGSVGElement::createSVGMatrix()
{
    return SVGMatrix::create();
}

Ref<SVGRect> SVGSVGElement::createSVGRect()
{
    return SVGRect::create();
}

Ref<SVGTransform> SVGSVGElement::createSVGTransform()
{
    return SVGTransform::create(SVGTransformValue::SVG_TRANSFORM_MATRIX);
}

Ref<SVGTransform> SVGSVGElement::createSVGTransformFromMatrix(DOMMatrix2DInit&& matrixInit)
{
    AffineTransform transform;
    if (matrixInit.a)
        transform.setA(*matrixInit.a);
    if (matrixInit.b)
        transform.setB(*matrixInit.b);
    if (matrixInit.c)
        transform.setC(*matrixInit.c);
    if (matrixInit.d)
        transform.setD(*matrixInit.d);
    if (matrixInit.e)
        transform.setE(*matrixInit.e);
    if (matrixInit.f)
        transform.setF(*matrixInit.f);
    return SVGTransform::create(transform);
}

AffineTransform SVGSVGElement::localCoordinateSpaceTransform(CTMScope mode) const
{
    AffineTransform viewBoxTransform;
    if (!viewBox().isEmpty()) {
        FloatSize size = currentViewportSizeExcludingZoom();
        viewBoxTransform = viewBoxToViewTransform(size.width(), size.height());
    }

    if (document().settings().layerBasedSVGEngineEnabled()) {
        // LBSE only uses this code path for operation on "detached" elements (no renderer).
        AffineTransform transform;
        if (!isOutermostSVGSVGElement()) {
            SVGLengthContext lengthContext(this);
            transform.translate(x().value(lengthContext), y().value(lengthContext));
        }

        if (viewBoxTransform.isIdentity())
            return transform;
        return transform.multiply(viewBoxTransform);
    }

    AffineTransform transform;
    if (!isOutermostSVGSVGElement()) {
        SVGLengthContext lengthContext(this);
        transform.translate(x().value(lengthContext), y().value(lengthContext));
    } else if (mode == CTMScope::ScreenScope) {
        if (CheckedPtr renderer = this->renderer()) {
            float pageZoomFactor = 1;

            if (CheckedPtr legacyRenderSVGRoot = dynamicDowncast<LegacyRenderSVGRoot>(*renderer)) {
                // Only undo page zoom (from the RenderView), preserving any CSS 'zoom'
                // contributions on this element or its ancestors in the result to match
                // the rendered transform (bug #96361).
                float effectiveZoom = renderer->style().usedZoom();
                pageZoomFactor = renderer->frame().pageZoomFactor();
                float cssZoomScale = effectiveZoom / pageZoomFactor;

                TransformState transformState(TransformState::ApplyTransformDirection, FloatPoint());
                renderer->mapLocalToContainer(nullptr, transformState, { MapCoordinatesMode::UseTransforms, MapCoordinatesMode::ApplyContainerFlip });

                auto accumulatedMatrix = transformState.releaseTrackedTransform();
                AffineTransform cssTransform = accumulatedMatrix->toAffineTransform();

                if (pageZoomFactor != 1) {
                    cssTransform.setE(cssTransform.e() / pageZoomFactor);
                    cssTransform.setF(cssTransform.f() / pageZoomFactor);
                }

                // The accumulated matrix maps from the border-box origin to the screen.
                // SVG content starts at the content box (after border+padding), so we
                // must include that offset. Convert to CSS pixels (divide by page zoom)
                // before composing. Compose BEFORE scaling a,b,c,d by CSS zoom, so the
                // border+padding offset is not multiplied by the CSS zoom scale.
                FloatSize borderAndPadding(legacyRenderSVGRoot->borderLeft() + legacyRenderSVGRoot->paddingLeft(), legacyRenderSVGRoot->borderTop() + legacyRenderSVGRoot->paddingTop());
                // Border+padding values are in layout units; use reciprocal
                // because FloatSize::scale() only multiplies, not divides.
                borderAndPadding.scale(1.0f / pageZoomFactor);
                cssTransform = cssTransform * AffineTransform::makeTranslation(borderAndPadding);

                // The a, b, c, d components from mapLocalToContainer reflect only CSS
                // transforms, not the CSS 'zoom' property. Scale them by the CSS zoom
                // so the CTM reflects the visual scaling from 'zoom'.
                if (cssZoomScale != 1)
                    cssTransform = cssTransform * AffineTransform::makeScale({ cssZoomScale, cssZoomScale });

                transform = cssTransform;
            } else {
                // Non-legacy SVG root (e.g., inner <svg>) — fallback to point mapping.
                FloatPoint location = renderer->localToAbsolute(FloatPoint(), MapCoordinatesMode::UseTransforms);
                transform.translate(location.x() - viewBoxTransform.e(), location.y() - viewBoxTransform.f());
            }

            // Subtract scroll offset in screen space (adjust e/f directly).
            if (RefPtr view = document().view()) {
                LayoutPoint scrollPosition = view->scrollPosition();
                scrollPosition.scale(1 / pageZoomFactor);
                transform.setE(transform.e() - scrollPosition.x().toDouble());
                transform.setF(transform.f() - scrollPosition.y().toDouble());
            }
        }
    }

    return transform.multiply(viewBoxTransform);
}

bool SVGSVGElement::rendererIsNeeded(const Style::ComputedStyle& style)
{
    if (!isValid())
        return false;
    // FIXME: We should respect display: none on the documentElement svg element
    // but many things in FrameView and SVGImage depend on the LegacyRenderSVGRoot when
    // they should instead depend on the RenderView.
    // https://bugs.webkit.org/show_bug.cgi?id=103493
    if (document().documentElement() == this)
        return true;
    return StyledElement::rendererIsNeeded(style);
}

RenderPtr<RenderElement> SVGSVGElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    if (isOutermostSVGSVGElement()) {
        if (document().settings().layerBasedSVGEngineEnabled()) {
            document().setMayHaveRenderedSVGRootElements();
            return createRenderer<RenderSVGRoot>(*this, WTF::move(style));
        }
        return createRenderer<LegacyRenderSVGRoot>(*this, WTF::move(style));
    }

    if (document().settings().layerBasedSVGEngineEnabled())
        return createRenderer<RenderSVGViewportContainer>(*this, WTF::move(style));
    return createRenderer<LegacyRenderSVGViewportContainer>(*this, WTF::move(style));
}

bool SVGSVGElement::isReplaced(const Style::ComputedStyle*) const
{
    return isOutermostSVGSVGElement();
}

Node::NeedsPostConnectionSteps SVGSVGElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    if (insertionType.connectedToDocument) {
        Ref document = this->document();
        CheckedRef svgExtensions = document->svgExtensions();
        svgExtensions->addTimeContainer(*this);
        if (!svgExtensions->areAnimationsPaused())
            unpauseAnimations();

        // Animations are started at the end of document parsing and after firing the load event,
        // but if we miss that train (deferred programmatic element insertion for example) we need
        // to initialize the time container here.
        if (!document->parsing() && !document->processingLoadEvent() && document->loadEventFinished())
            m_timeContainer->begin();
    }

    if (!transform().isEmpty())
        invalidatePresentationalHintStyle();

    return SVGGraphicsElement::insertionSteps(insertionType, parentOfInsertedTree);
}

void SVGSVGElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    if (removalType.disconnectedFromDocument) {
        Ref<Document> document = this->document();
        protect(document->svgExtensions())->removeTimeContainer(*this);
        pauseAnimations();
    }

    if (!transform().isEmpty())
        invalidatePresentationalHintStyle();

    SVGGraphicsElement::removingSteps(removalType, oldParentOfRemovedTree);
}

void SVGSVGElement::pauseAnimations()
{
    Ref timeContainer = m_timeContainer;
    if (!timeContainer->isPaused())
        timeContainer->pause();
}

void SVGSVGElement::unpauseAnimations()
{
    Ref timeContainer = m_timeContainer;
    if (timeContainer->isPaused())
        timeContainer->resume();
}

bool SVGSVGElement::resumePausedAnimationsIfNeeded(const IntRect& visibleRect)
{
    bool animationEnabled = document().page() ? document().page()->imageAnimationEnabled() : true;
    if (!animationEnabled || !renderer() || !protect(renderer())->isVisibleInDocumentRect(visibleRect))
        return false;

    unpauseAnimations();
    return true;
}

bool SVGSVGElement::animationsPaused() const
{
    return timeContainer().isPaused();
}

float SVGSVGElement::getCurrentTime() const
{
    return narrowPrecisionToFloat(protect(timeContainer())->elapsed().value());
}

void SVGSVGElement::setCurrentTime(float seconds)
{
    ASSERT(std::isfinite(seconds));
    protect(timeContainer())->setElapsed(std::max(seconds, 0.0f));
}

bool SVGSVGElement::selfHasRelativeLengths() const
{
    return x().isRelative()
        || y().isRelative()
        || width().isRelative()
        || height().isRelative()
        || hasAttribute(SVGNames::viewBoxAttr);
}

bool SVGSVGElement::hasTransformRelatedAttributes() const
{
    if (isOutermostSVGSVGElement() ? !!supplementalTransform() : SVGGraphicsElement::hasTransformRelatedAttributes())
        return true;

    return x().valueInSpecifiedUnits() || y().valueInSpecifiedUnits() || !viewBox().isEmpty();
}

static bool isEmbeddedThroughSVGImage(const SVGSVGElement& element)
{
    return element.document().documentElement() == &element && isInSVGImage(&element);
}

bool SVGSVGElement::hasSynthesizedViewBoxForSVGImage() const
{
    // An SVG document embedded through SVGImage is resized to the container size chosen by the
    // embedder. Without an explicit viewBox the content has to stretch to that size, which is
    // modeled by synthesizing a viewBox from the width and height, see synthesizedViewBoxForSVGImage().
    // A view that sets no viewBox of its own keeps the synthesized one.
    if (m_useCurrentView && m_viewSpec && m_viewSpec->hasValidViewBox())
        return false;
    return viewBox().isEmpty() && isEmbeddedThroughSVGImage(*this);
}

bool SVGSVGElement::viewBoxDisablesPainting() const
{
    if (m_useCurrentView)
        return m_viewSpec && m_viewSpec->hasEmptyViewBox();
    return hasEmptyViewBox();
}

FloatRect SVGSVGElement::currentViewBoxRect() const
{
    if (m_useCurrentView) {
        if (auto* viewSpec = m_viewSpec.get(); viewSpec && viewSpec->hasValidViewBox())
            return viewSpec->viewBox();
    } else if (auto viewBox = this->viewBox(); !viewBox.isEmpty())
        return viewBox;

    if (!hasSynthesizedViewBoxForSVGImage())
        return { };

    // If no viewBox is specified but non-relative width/height values, then we
    // should always synthesize a viewBox if we're embedded through a SVGImage.
    return { 0, 0, intrinsicWidth(), intrinsicHeight() };
}

FloatRect SVGSVGElement::synthesizedViewBoxForSVGImage(float viewWidth, float viewHeight) const
{
    ASSERT(hasSynthesizedViewBoxForSVGImage());

    // Unlike currentViewBoxRect(), which feeds intrinsic sizing, this depends on the viewport.
    auto synthesizeAxis = [&](const SVGLengthValue& length, float viewportLength) -> float {
        if (length.lengthType() == SVGLengthType::Percentage)
            return viewportLength * length.valueInSpecifiedUnits() / 100;
        SVGLengthContext lengthContext(this);
        return length.value(lengthContext);
    };

    return { 0, 0, synthesizeAxis(width(), viewWidth), synthesizeAxis(height(), viewHeight) };
}

FloatSize SVGSVGElement::currentViewportSizeExcludingZoom() const
{
    // The cache is only flushed from the LBSE renderers (RenderSVGRoot / RenderSVGViewportContainer),
    // so only serve cached values when LBSE is active. The legacy engine always recomputes.
    if (!document().settings().layerBasedSVGEngineEnabled())
        return computeCurrentViewportSizeExcludingZoom();

    if (!m_cachedViewportSizeExcludingZoom)
        m_cachedViewportSizeExcludingZoom = computeCurrentViewportSizeExcludingZoom();
    return *m_cachedViewportSizeExcludingZoom;
}

FloatSize SVGSVGElement::viewportSizeForLengthResolution() const
{
    auto compute = [&]() -> FloatSize {
        if (hasSynthesizedViewBoxForSVGImage()) {
            auto viewportSize = currentViewportSizeExcludingZoom();
            auto viewBoxSize = synthesizedViewBoxForSVGImage(viewportSize.width(), viewportSize.height()).size();
            return viewBoxSize.isEmpty() ? viewportSize : viewBoxSize;
        }
        auto viewBoxSize = currentViewBoxRect().size();
        return viewBoxSize.isEmpty() ? currentViewportSizeExcludingZoom() : viewBoxSize;
    };

    if (!document().settings().layerBasedSVGEngineEnabled())
        return compute();

    if (!m_cachedViewportSizeForLengthResolution)
        m_cachedViewportSizeForLengthResolution = compute();
    return *m_cachedViewportSizeForLengthResolution;
}

FloatSize SVGSVGElement::computeCurrentViewportSizeExcludingZoom() const
{
    FloatSize viewportSize;

    if (renderer()) {
        if (CheckedPtr svgRoot = dynamicDowncast<LegacyRenderSVGRoot>(renderer()))
            viewportSize = svgRoot->contentBoxRect().size() / svgRoot->style().usedZoom();
        else if (auto* svgViewportContainer = dynamicDowncast<LegacyRenderSVGViewportContainer>(renderer()))
            viewportSize = svgViewportContainer->viewport().size();
        else if (CheckedPtr svgRoot = dynamicDowncast<RenderSVGRoot>(renderer()))
            viewportSize = svgRoot->contentBoxRect().size() / svgRoot->style().usedZoom();
        else if (auto* svgViewportContainer = dynamicDowncast<RenderSVGViewportContainer>(renderer()))
            viewportSize = svgViewportContainer->viewport().size();
        else {
            ASSERT_NOT_REACHED();
            return { };
        }
    }

    if (!viewportSize.isEmpty())
        return viewportSize;

    if (!(hasIntrinsicWidth() && hasIntrinsicHeight()))
        return { };

    return { intrinsicWidth(), intrinsicHeight() };
}

bool SVGSVGElement::hasIntrinsicWidth() const
{
    return width().lengthType() != SVGLengthType::Percentage;
}

bool SVGSVGElement::hasIntrinsicHeight() const
{
    return height().lengthType() != SVGLengthType::Percentage;
}

float SVGSVGElement::intrinsicWidth() const
{
    if (width().lengthType() == SVGLengthType::Percentage)
        return 0;

    SVGLengthContext lengthContext(this);
    return width().value(lengthContext);
}

float SVGSVGElement::intrinsicHeight() const
{
    if (height().lengthType() == SVGLengthType::Percentage)
        return 0;

    SVGLengthContext lengthContext(this);
    return height().value(lengthContext);
}

NaturalDimensions SVGSVGElement::naturalDimensions() const
{
    return naturalDimensions(viewBox());
}

NaturalDimensions SVGSVGElement::naturalDimensionsForFragment(const SVGFragmentIdentifierCandidates& candidates, AllowsSpatialMediaFragments allowsSpatialMediaFragments)
{
    // https://svgwg.org/svg2-draft/coords.html#SizingSVGInCSS
    auto viewBox = viewBoxForFragment(candidates.asWritten(), allowsSpatialMediaFragments);
    if (!viewBox && candidates.percentDecoded())
        viewBox = viewBoxForFragment(*candidates.percentDecoded(), allowsSpatialMediaFragments);
    return viewBox ? naturalDimensions(*viewBox) : naturalDimensions();
}

NaturalDimensions SVGSVGElement::naturalDimensions(const FloatRect& viewBox) const
{
    NaturalDimensions naturalDimensions;

    if (hasIntrinsicWidth())
        naturalDimensions.width = intrinsicWidth();
    if (hasIntrinsicHeight())
        naturalDimensions.height = intrinsicHeight();

    // A ratio from a width or height of 0 would count as degenerate so the viewBox's size is used instead.
    // See https://github.com/w3c/csswg-drafts/issues/6286#issuecomment-866986544.
    if (naturalDimensions.width.value_or(0) > 0 && naturalDimensions.height.value_or(0) > 0)
        naturalDimensions.aspectRatio = FloatSize { *naturalDimensions.width, *naturalDimensions.height };
    else if (auto viewBoxSize = viewBox.size(); !viewBoxSize.isEmpty())
        naturalDimensions.aspectRatio = viewBoxSize;

    return naturalDimensions;
}

bool SVGSVGElement::hasIntrinsicDimensions() const
{
    if (hasIntrinsicWidth() && hasIntrinsicHeight())
        return true;
    return !currentViewBoxRect().isEmpty();
}

AffineTransform SVGSVGElement::viewBoxToViewTransform(float viewWidth, float viewHeight) const
{
    SVGPreserveAspectRatioValue none { SVGPreserveAspectRatioValue::SVG_PRESERVEASPECTRATIO_NONE, SVGPreserveAspectRatioValue::SVG_MEETORSLICE_MEET };

    if (!m_useCurrentView || !m_viewSpec) {
        // If we synthesized a viewBox (no explicit viewBox but embedded through SVGImage),
        // we should also synthesize preserveAspectRatio="none" to allow stretching.
        if (hasSynthesizedViewBoxForSVGImage())
            return SVGFitToViewBox::viewBoxToViewTransform(synthesizedViewBoxForSVGImage(viewWidth, viewHeight), none, viewWidth, viewHeight);

        auto currentViewBox = currentViewBoxRect();
        if (m_ignoresPreserveAspectRatioForSVGImage)
            return SVGFitToViewBox::viewBoxToViewTransform(currentViewBox, none, viewWidth, viewHeight);

        return SVGFitToViewBox::viewBoxToViewTransform(currentViewBox, preserveAspectRatio(), viewWidth, viewHeight);
    }

    RefPtr viewSpec = m_viewSpec;
    AffineTransform transform;
    if (hasSynthesizedViewBoxForSVGImage())
        transform = SVGFitToViewBox::viewBoxToViewTransform(synthesizedViewBoxForSVGImage(viewWidth, viewHeight), none, viewWidth, viewHeight);
    else
        transform = SVGFitToViewBox::viewBoxToViewTransform(currentViewBoxRect(), m_ignoresPreserveAspectRatioForSVGImage ? none : viewSpec->preserveAspectRatio(), viewWidth, viewHeight);
    transform *= protect(viewSpec->transform())->concatenate().value_or(identity);
    return transform;
}

RefPtr<SVGViewElement> SVGSVGElement::findViewAnchor(StringView fragmentIdentifier) const
{
    return dynamicDowncast<SVGViewElement>(protect(document())->findAnchor(fragmentIdentifier));
}

SVGSVGElement* SVGSVGElement::findRootAnchor(StringView fragmentIdentifier) const
{
    if (!findViewAnchor(fragmentIdentifier))
        return nullptr;
    return dynamicDowncast<SVGSVGElement>(document().documentElement());
}

void SVGSVGElement::invalidateCurrentView(RenderElement& renderer)
{
    if (renderer.document().settings().layerBasedSVGEngineEnabled()) {
        if (CheckedPtr svgRoot = dynamicDowncast<RenderSVGRoot>(renderer)) {
            ASSERT(svgRoot->viewportContainer());
            protect(svgRoot->viewportContainer())->updateHasSVGTransformFlags();
        }
        updateSVGRendererForElementChange();
        return;
    }

    LegacyRenderSVGResource::markForLayoutAndParentResourceInvalidation(renderer);
}

auto SVGSVGElement::resolveViewForFragment(const SVGFragmentIdentifier& fragmentIdentifier, AllowsSpatialMediaFragments allowsSpatialMediaFragments, SVGViewSpec& view) const -> std::optional<SelectedView>
{
    // https://w3c.github.io/svgwg/svg2-draft/linking.html#SVGFragmentIdentifiersDefinitions

    return WTF::switchOn(fragmentIdentifier.value(),
        [](const SVGFragmentIdentifier::InvalidViewSpecification&) -> std::optional<SelectedView> {
            return std::nullopt;
        },
        [&](const SVGFragmentIdentifier::ViewSpecification& viewSpecification) -> std::optional<SelectedView> {
            // Spec: Unspecified parameters of the svgView specification don't reset the values defined on the root 'svg' element.
            copyViewAttributesTo(view);
            view.apply(viewSpecification);
            return SelectedView { };
        },
        [&](const SVGFragmentIdentifier::IdentifierOrMediaFragment& identifierOrMediaFragment) -> std::optional<SelectedView> {
            // Spec: If the SVG fragment identifier addresses a "view" element within an SVG document (e.g., MyDrawing.svg#MyView)
            // then the root 'svg' element is displayed in the SVG viewport.
            // Any view specification attributes included on the given "view" element override the corresponding view specification
            // attributes on the root 'svg' element.
            if (RefPtr viewElement = findViewAnchor(identifierOrMediaFragment.identifier)) {
                copyViewAttributesTo(view, *viewElement);
                return SelectedView { WTF::move(viewElement) };
            }

            if (allowsSpatialMediaFragments == AllowsSpatialMediaFragments::Yes && identifierOrMediaFragment.spatialMediaFragment) {
                if (auto fragmentViewBox = identifierOrMediaFragment.spatialMediaFragment->viewBox(naturalDimensions())) {
                    copyViewAttributesTo(view);
                    view.setViewBox(*fragmentViewBox);
                    return SelectedView { };
                }
            }

            return std::nullopt;
        }
    );
}

std::optional<FloatRect> SVGSVGElement::viewBoxForFragment(const SVGFragmentIdentifier& fragmentIdentifier, AllowsSpatialMediaFragments allowsSpatialMediaFragments)
{
    Ref view = SVGViewSpec::create(*this);
    if (!resolveViewForFragment(fragmentIdentifier, allowsSpatialMediaFragments, view) || !view->hasValidViewBox())
        return std::nullopt;
    return view->viewBox();
}

void SVGSVGElement::setCurrentViewElement(SVGViewElement& viewElement)
{
    if (m_currentViewElement == &viewElement)
        return;

    // Remove the link from the previous SVGViewElement to this element.
    if (RefPtr previousViewElement = m_currentViewElement) {
        ASSERT(previousViewElement->targetElement() == this);
        previousViewElement->resetTargetElement();
    }

    m_currentViewElement = viewElement;
    viewElement.setTargetElement(*this);
}

bool SVGSVGElement::setViewForFragment(StringView fragmentIdentifier)
{
    Ref view = currentView();
    view->reset();

    bool hadUseCurrentView = m_useCurrentView;
    auto allowsSpatialMediaFragments = document().settings().svgSpatialMediaFragmentsEnabled() ? AllowsSpatialMediaFragments::Yes : AllowsSpatialMediaFragments::No;
    auto selectedView = resolveViewForFragment(SVGFragmentIdentifier { fragmentIdentifier }, allowsSpatialMediaFragments, view);
    m_useCurrentView = selectedView.has_value();

    if (!selectedView)
        view->reset();
    else if (RefPtr viewElement = selectedView->viewElement) {
        setCurrentViewElement(*viewElement);
        m_currentViewFragmentIdentifier = fragmentIdentifier.toString();
    }

    if (CheckedPtr renderer = this->renderer(); renderer && (hadUseCurrentView || m_useCurrentView))
        invalidateCurrentView(*renderer);

    // FIXME: We need to decide which <svg> to focus on, and zoom to it.
    // FIXME: We need to actually "highlight" the viewTarget(s).
    return m_useCurrentView;
}

void SVGSVGElement::resetViewToDefault()
{
    if (!m_useCurrentView && m_currentViewFragmentIdentifier.isEmpty())
        return;

    if (RefPtr viewSpec = m_viewSpec)
        viewSpec->reset();

    if (!m_currentViewFragmentIdentifier.isEmpty()) {
        if (RefPtr rootElement = findRootAnchor(m_currentViewFragmentIdentifier)) {
            Ref view = rootElement->currentView();
            view->setViewBox(viewBox());
            view->setPreserveAspectRatio(preserveAspectRatio());
            view->setZoomAndPan(zoomAndPan());
            m_currentViewFragmentIdentifier = { };
        }
    }

    m_useCurrentView = false;

    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return;

    if (document().settings().layerBasedSVGEngineEnabled()) {
        renderer->repaint();
        return;
    }

    LegacyRenderSVGResource::markForLayoutAndParentResourceInvalidation(*renderer);
}

void SVGSVGElement::copyViewAttributesTo(SVGViewSpec& view) const
{
    if (hasValidViewBox())
        view.setViewBox(viewBox());
    else
        view.resetViewBox();
    view.setPreserveAspectRatio(preserveAspectRatio());
    view.setZoomAndPan(zoomAndPan());
}

void SVGSVGElement::copyViewAttributesTo(SVGViewSpec& view, const SVGViewElement& viewElement) const
{
    copyViewAttributesTo(view);

    if (viewElement.hasValidViewBox())
        view.setViewBox(viewElement.viewBox());

    if (viewElement.hasAttribute(SVGNames::preserveAspectRatioAttr))
        view.setPreserveAspectRatio(viewElement.preserveAspectRatio());

    if (viewElement.hasAttribute(SVGNames::zoomAndPanAttr))
        view.setZoomAndPan(viewElement.zoomAndPan());
}

void SVGSVGElement::inheritViewAttributes(const SVGViewElement& viewElement)
{
    m_useCurrentView = true;
    copyViewAttributesTo(protect(currentView()), viewElement);
}

void SVGSVGElement::prepareForDocumentSuspension()
{
    pauseAnimations();
}

void SVGSVGElement::resumeFromDocumentSuspension()
{
    unpauseAnimations();
}

// getElementById on SVGSVGElement is restricted to only the child subtree defined by the <svg> element.
// See http://www.w3.org/TR/SVG11/struct.html#InterfaceSVGSVGElement
RefPtr<Element> SVGSVGElement::getElementById(const AtomString& id)
{
    if (id.isNull())
        return nullptr;

    if (!isInTreeScope()) [[unlikely]] {
        for (auto& element : descendantsOfType<Element>(*this)) {
            if (element.getIdAttribute() == id)
                return &element;
        }
        return nullptr;
    }

    Ref scope = treeScope();
    RefPtr element = scope->getElementById(id);
    if (element && element->isDescendantOf(*this))
        return element;
    if (scope->containsMultipleElementsWithId(id)) {
        for (auto& element : *scope->getAllElementsById(id)) {
            if (element->isDescendantOf(*this))
                return element.ptr();
        }
    }

    return nullptr;
}

bool SVGSVGElement::isValid() const
{
    return SVGTests::isValid();
}

bool SVGSVGElement::supportsFocus() const
{
    // Per the SVG focus model, the document root element of an interactive document is
    // focusable and has its tabindex focus flag set, even without an explicit tabindex
    // attribute. SVG images are not interactive documents.
    // https://w3c.github.io/svgwg/svg2-draft/interact.html#Focus
    if (document().documentElement() == this && !isInSVGImage(this))
        return true;
    return SVGGraphicsElement::supportsFocus();
}

}
