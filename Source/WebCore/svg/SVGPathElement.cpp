/*
 * Copyright (C) 2004, 2005, 2006, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2018-2024 Apple Inc. All rights reserved.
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
#include "SVGPathElement.h"

#include "CSSPathValue.h"
#include "ContainerNodeInlines.h"
#include "LegacyRenderSVGPath.h"
#include "LegacyRenderSVGResource.h"
#include "MutableStyleProperties.h"
#include "RenderSVGPath.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementTypeHelpers.h"
#include "SVGMPathElement.h"
#include "SVGNames.h"
#include "SVGPathByteStreamSource.h"
#include "SVGPathDataSettings.h"
#include "SVGPathParser.h"
#include "SVGPathSegmentsBuilder.h"
#include "SVGPathSegmentsSource.h"
#include "SVGPathUtilities.h"
#include "SVGPoint.h"
#include "SVGTextPathElement.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePropertiesInlines.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGPathElement);

class PathCache {
public:
    NODELETE static PathCache& singleton();

    std::optional<DataRef<SVGPathByteStream::Data>> get(const AtomString& attributeValue) const;
    void add(const AtomString& attributeValue, DataRef<SVGPathByteStream::Data>);
    void clear();

private:
    friend class NeverDestroyed<PathCache, MainThreadAccessTraits>;
    PathCache() = default;

    HashMap<AtomString, DataRef<SVGPathByteStream::Data>> m_cache;
    uint64_t m_sizeInBytes { 0 };
    static constexpr uint64_t maxItemSizeInBytes = 5 * 1024; // 5 Kb.
    static constexpr uint64_t maxCacheSizeInBytes = 150 * 1024; // 150 Kb.
};

PathCache& PathCache::singleton()
{
    static MainThreadNeverDestroyed<PathCache> cache;
    return cache;
}

std::optional<DataRef<SVGPathByteStream::Data>> PathCache::get(const AtomString& attributeValue) const
{
    return m_cache.getOptional(attributeValue);
}

void PathCache::add(const AtomString& attributeValue, DataRef<SVGPathByteStream::Data> data)
{
    size_t newDataSize = data->size();
    if (newDataSize > maxItemSizeInBytes) [[unlikely]]
        return;

    m_sizeInBytes += newDataSize;
    while (m_sizeInBytes > maxCacheSizeInBytes) {
        ASSERT(!m_cache.isEmpty());
        auto iteratorToRemove = m_cache.random();
        ASSERT(iteratorToRemove != m_cache.end());
        ASSERT(m_sizeInBytes >= iteratorToRemove->value->size());
        m_sizeInBytes -= iteratorToRemove->value->size();
        m_cache.remove(iteratorToRemove);
    }
    m_cache.add(attributeValue, WTF::move(data));
}

void PathCache::clear()
{
    m_cache.clear();
    m_sizeInBytes = 0;
}

inline SVGPathElement::SVGPathElement(const QualifiedName& tagName, Document& document)
    : SVGGeometryElement(tagName, document, PropertyRegistry::singleton())
{
    ASSERT(hasTagName(SVGNames::pathTag));

    static bool didRegistration = false;
    if (!didRegistration) [[unlikely]] {
        didRegistration = true;
        PropertyRegistry::registerProperty<SVGNames::dAttr, &SVGPathElement::m_path>();
    }
}

Ref<SVGPathElement> SVGPathElement::create(const QualifiedName& tagName, Document& document)
{
    return adoptRef(*new SVGPathElement(tagName, document));
}

void SVGPathElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (name == SVGNames::dAttr) {
        auto& cache = PathCache::singleton();
        Ref pathBaseVal = protect(m_path)->baseVal();
        if (newValue.isEmpty())
            pathBaseVal->clearByteStreamData();
        else if (auto data = cache.get(newValue))
            pathBaseVal->updateByteStreamData(WTF::move(data.value()));
        else if (pathBaseVal->parse(newValue))
            cache.add(newValue, pathBaseVal->existingPathByteStream().data());
        else
            protect(protect(document())->svgExtensions())->reportError(makeString("Problem parsing d=\""_s, newValue, "\""_s));
    }

    SVGGeometryElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

void SVGPathElement::clearCache()
{
    PathCache::singleton().clear();
}

Vector<SVGPathSegment> SVGPathElement::getPathData(SVGPathDataSettings&& settings) const
{
    // Not pathByteStream(), which prefers the CSS "d" property and then the
    // animated value. The spec reads the base value of the attribute.
    Ref pathBaseVal = protect(m_path)->baseVal();
    auto& byteStream = pathBaseVal->pathByteStream();
    if (byteStream.isEmpty())
        return { };

    Vector<SVGPathSegment> result;
    SVGPathSegmentsBuilder builder(result);
    SVGPathByteStreamSource source(byteStream);
    SVGPathParser::parse(source, builder, settings.normalize ? NormalizedParsing : UnalteredParsing);
    return result;
}

void SVGPathElement::setPathData(Vector<SVGPathSegment>&& pathData)
{
    SVGPathByteStream byteStream;
    SVGPathSegmentsSource source(pathData);
    SVGPathParser::parseToByteStream(source, byteStream, UnalteredParsing);

    if (byteStream.isEmpty()) {
        removeAttribute(SVGNames::dAttr);
        return;
    }

    String d;
    buildStringFromByteStream(byteStream, d, UnalteredParsing);

    // Through setAttribute, so mutation observers fire and <use> instances and
    // markers are invalidated.
    setAttribute(SVGNames::dAttr, AtomString { d });
}

std::optional<SVGPathSegment> SVGPathElement::getPathSegmentAtLength(float distance) const
{
    Ref pathBaseVal = protect(m_path)->baseVal();
    auto& byteStream = pathBaseVal->pathByteStream();
    if (byteStream.isEmpty())
        return std::nullopt;

    // The spec clamps to [0, total length] first. Without the upper clamp, a
    // path ending in a zero-length segment (such as "L 0 0 Z") would return
    // that segment instead of the last one with length.
    distance = std::clamp(distance, 0.0f, getTotalLengthOfSVGPathByteStream(byteStream));

    // Stops on the first segment whose end reaches the distance, which is the
    // earlier segment on a boundary.
    auto index = getSVGPathSegAtLengthFromSVGPathByteStream(byteStream, distance);

    Vector<SVGPathSegment> segments;
    SVGPathSegmentsBuilder builder(segments);
    SVGPathByteStreamSource source(byteStream);
    SVGPathParser::parse(source, builder, UnalteredParsing);

    if (index >= segments.size())
        return std::nullopt;

    auto segment = WTF::move(borrow(segments)[index]);
    segment.index = index;
    return segment;
}

void SVGPathElement::svgAttributeChanged(const QualifiedName& attrName)
{
    if (PropertyRegistry::isKnownAttribute(attrName)) {
        ASSERT(attrName == SVGNames::dAttr);
        InstanceInvalidationGuard guard(*this);
        invalidatePathDependencies();

        if (auto* path = dynamicDowncast<RenderSVGPath>(renderer()))
            path->setNeedsShapeUpdate();

        if (auto* path = dynamicDowncast<LegacyRenderSVGPath>(renderer()))
            path->setNeedsShapeUpdate();

        if (document().settings().cssDPropertyEnabled())
            invalidatePresentationalHintStyle(attrName);
        else
            updateSVGRendererForElementChange();
        invalidateResourceImageBuffersIfNeeded();
        return;
    }

    SVGGeometryElement::svgAttributeChanged(attrName);
}

void SVGPathElement::invalidatePathDependencies()
{
    // <mpath> and <textPath> dependencies are not handled in markForLayoutAndParentResourceInvalidation
    // when this <path> has no renderer, so we update them manually.
    for (auto& element : referencingElements()) {
        if (RefPtr mpathElement = dynamicDowncast<SVGMPathElement>(element.get()))
            mpathElement->targetPathChanged();
        else if (RefPtr textPathElement = dynamicDowncast<SVGTextPathElement>(element.get()))
            textPathElement->updateSVGRendererForElementChange();
    }
}

Node::NeedsPostConnectionSteps SVGPathElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    auto result = SVGGeometryElement::insertionSteps(insertionType, parentOfInsertedTree);
    invalidatePathDependencies();
    return result;
}

void SVGPathElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    SVGGeometryElement::removingSteps(removalType, oldParentOfRemovedTree);
    invalidatePathDependencies();
}

float SVGPathElement::getTotalLength() const
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    return getTotalLengthOfSVGPathByteStream(pathByteStream());
}

ExceptionOr<Ref<SVGPoint>> SVGPathElement::getPointAtLength(float distance) const
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    // Spec: If it is not able to compute the total length of path, then throw.
    if (pathByteStream().isEmpty())
        return Exception { ExceptionCode::InvalidStateError, "The element's path is empty."_s };

    // Spec: Clamp distance to [0, length].
    distance = clampTo<float>(distance, 0, getTotalLength());

    // Spec: Return a newly created, detached SVGPoint object.
    return SVGPoint::create(getPointAtLengthOfSVGPathByteStream(pathByteStream(), distance));
}

unsigned SVGPathElement::getPathSegAtLength(float length) const
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    return getSVGPathSegAtLengthFromSVGPathByteStream(pathByteStream(), length);
}

FloatRect SVGPathElement::getBBox(StyleUpdateStrategy styleUpdateStrategy)
{
    if (styleUpdateStrategy == StyleUpdateStrategy::Allow)
        protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    // FIXME: Eventually we should support getBBox for detached elements.
    // FIXME: If the path is null it means we're calling getBBox() before laying out this element,
    // which is an error.

    if (CheckedPtr path = dynamicDowncast<RenderSVGPath>(renderer()); path && path->hasPath())
        return path->path().boundingRect();

    if (CheckedPtr path = dynamicDowncast<LegacyRenderSVGPath>(renderer()); path && path->hasPath())
        return path->path().boundingRect();

    return { };
}

RenderPtr<RenderElement> SVGPathElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    if (document().settings().layerBasedSVGEngineEnabled())
        return createRenderer<RenderSVGPath>(*this, WTF::move(style));
    return createRenderer<LegacyRenderSVGPath>(*this, WTF::move(style));
}

const SVGPathByteStream& SVGPathElement::pathByteStream() const
{
    if (document().settings().cssDPropertyEnabled()) {
        if (CheckedPtr renderer = this->renderer()) {
            if (auto& pathFunction = renderer->style().d().tryPath())
                return pathFunction->parameters.data.byteStream;
            return SVGPathByteStream::empty();
        }

        if (CheckedPtr style = const_cast<SVGPathElement&>(*this).computedStyle()) {
            if (auto& pathFunction = style->d().tryPath())
                return pathFunction->parameters.data.byteStream;
            return SVGPathByteStream::empty();
        }
    }

    return Ref { m_path }->currentPathByteStream();
}

Path SVGPathElement::path() const
{
    if (document().settings().cssDPropertyEnabled()) {
        if (CheckedPtr renderer = this->renderer()) {
            CheckedRef style = renderer->style();
            if (auto& pathFunction = style->d().tryPath())
                return Style::path(pathFunction->parameters, FloatRect { }, style->usedZoomForLength());
            return { };
        }
    }

    return Ref { m_path }->currentPath();
}

void SVGPathElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    if (name == SVGNames::dAttr && document().settings().cssDPropertyEnabled())
        collectDPresentationalHint(style);
    else
        SVGGeometryElement::collectPresentationalHintsForAttribute(name, value, style);
}

void SVGPathElement::collectExtraStyleForPresentationalHints(MutableStyleProperties& style)
{
    if (!document().settings().cssDPropertyEnabled())
        return;
    if (!style.hasProperty(CSSPropertyID::D))
        collectDPresentationalHint(style);
}

void SVGPathElement::collectDPresentationalHint(MutableStyleProperties& style)
{
    ASSERT(document().settings().cssDPropertyEnabled());
    // In the case of the `d` property, we want to avoid providing a string value since it will require
    // the path data to be parsed again and path data can be unwieldy.
    auto property = cssPropertyIdForSVGAttributeName(SVGNames::dAttr);
    // The fill rule value passed here is not relevant for the `d` property.
    auto cssPathValue = CSSPathValue::create(CSS::PathFunction { CSS::Keyword::Nonzero { }, CSS::Path::Data { Ref { m_path }->currentPathByteStream() } });
    addPropertyToPresentationalHintStyle(style, property, WTF::move(cssPathValue));
}

void SVGPathElement::pathDidChange()
{
    invalidatePathDependencies();
}

}
