/*
 * Copyright (C) 2004-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2016 Google Inc. All rights reserved.
 *           (C) 2005 Rob Buis <buis@kde.org>
 *           (C) 2006 Alexander Kellett <lypanov@kde.org>
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "SVGRenderTreeAsText.h"

#include "ColorSerialization.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorInlineBox.h"
#include "InlineIteratorSVGTextBox.h"
#include "LegacyRenderSVGImage.h"
#include "LegacyRenderSVGResourceClipperInlines.h"
#include "LegacyRenderSVGResourceContainerInlines.h"
#include "LegacyRenderSVGResourceFilterInlines.h"
#include "LegacyRenderSVGResourceLinearGradientInlines.h"
#include "LegacyRenderSVGResourceMarkerInlines.h"
#include "LegacyRenderSVGResourceMaskerInlines.h"
#include "LegacyRenderSVGResourcePattern.h"
#include "LegacyRenderSVGResourceRadialGradientInlines.h"
#include "LegacyRenderSVGResourceSolidColor.h"
#include "LegacyRenderSVGRoot.h"
#include "LegacyRenderSVGShapeInlines.h"
#include "NodeRenderStyle.h"
#include "NullGraphicsContext.h"
#include "PathOperation.h"
#include "RenderElementInlines.h"
#include "RenderImage.h"
#include "RenderIterator.h"
#include "RenderObjectInlines.h"
#include "RenderObjectTypeSwitch.h"
#include "RenderSVGContainer.h"
#include "RenderSVGGradientStopInlines.h"
#include "RenderSVGInlineText.h"
#include "RenderSVGRoot.h"
#include "RenderSVGShapeInlines.h"
#include "RenderSVGText.h"
#include "SVGCircleElement.h"
#include "SVGElementTypeHelpers.h"
#include "SVGEllipseElement.h"
#include "SVGLineElement.h"
#include "SVGPathElement.h"
#include "SVGPathUtilities.h"
#include "SVGPolyElement.h"
#include "SVGRectElement.h"
#include "SVGStopElement.h"
#include "SVGTextFragment.h"
#include "Settings.h"
#include "StyleCachedImage.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include <math.h>
#include <wtf/Borrow.h>

namespace WebCore {

/** class + iomanip to help streaming list separators, i.e. ", " in string "a, b, c, d"
 * Can be used in cases where you don't know which item in the list is the first
 * one to be printed, but still want to avoid strings like ", b, c".
 */
class TextStreamSeparator {
public:
    TextStreamSeparator(char16_t s)
        : m_separator(s)
        , m_needToSeparate(false)
    {
    }

private:
    friend TextStream& operator<<(TextStream&, TextStreamSeparator&);

    char16_t m_separator;
    bool m_needToSeparate;
};

TextStream& operator<<(TextStream& ts, TextStreamSeparator& sep)
{
    if (sep.m_needToSeparate)
        ts << sep.m_separator;
    else
        sep.m_needToSeparate = true;
    return ts;
}

static TextStream& operator<<(TextStream& ts, const DashArray& a)
{
    ts << '{';
    bool isFirst = true;
    for (auto& value : a) {
        if (isFirst)
            isFirst = false;
        else
            ts << ", "_s;
        ts << value;
    }
    ts << '}';
    return ts;
}

template<typename ValueType>
static void writeNameValuePair(TextStream& ts, ASCIILiteral name, ValueType value)
{
    ts << " ["_s << name << '=' << value << ']';
}

template<typename ValueType>
static void writeNameAndQuotedValue(TextStream& ts, ASCIILiteral name, ValueType value)
{
    ts << " ["_s << name << "=\""_s << value << "\"]"_s;
}

static void writeIfNotEmpty(TextStream& ts, ASCIILiteral name, const String& value)
{
    if (!value.isEmpty())
        writeNameValuePair(ts, name, value);
}

template<typename ValueType>
static void writeIfNotDefault(TextStream& ts, ASCIILiteral name, ValueType value, ValueType defaultValue)
{
    if (value != defaultValue)
        writeNameValuePair(ts, name, value);
}

static TextStream& operator<<(TextStream& ts, const SVGUnitTypes::SVGUnitType& unitType)
{
    ts << SVGPropertyTraits<SVGUnitTypes::SVGUnitType>::toString(unitType);
    return ts;
}

static TextStream& operator<<(TextStream& ts, const SVGMarkerUnitsType& markerUnit)
{
    ts << SVGPropertyTraits<SVGMarkerUnitsType>::toString(markerUnit);
    return ts;
}

static TextStream& operator<<(TextStream& ts, const SVGSpreadMethodType& type)
{
    ts << SVGPropertyTraits<SVGSpreadMethodType>::toString(type).convertToASCIIUppercase();
    return ts;
}

static void writeSVGPaintingResource(TextStream& ts, const LegacyRenderSVGResource& resource)
{
    if (auto* solidColorResource = dynamicDowncast<LegacyRenderSVGResourceSolidColor>(resource)) {
        ts << "[type=SOLID] [color="_s << solidColorResource->color() << ']';
        return;
    }

    auto resourceType = resource.resourceType();
    if (resourceType == PatternResourceType)
        ts << "[type=PATTERN]"_s;
    else if (resourceType == LinearGradientResourceType)
        ts << "[type=LINEAR-GRADIENT]"_s;
    else if (resourceType == RadialGradientResourceType)
        ts << "[type=RADIAL-GRADIENT]"_s;

    // All other resources derive from LegacyRenderSVGResourceContainer.
    auto& container = downcast<LegacyRenderSVGResourceContainer>(resource);
    ts << " [id=\""_s << container.element().getIdAttribute() << "\"]"_s;
}

static void writeSVGFillPaintingResource(TextStream& ts, const RenderElement& renderer, const LegacyRenderSVGResource& fillPaintingResource)
{
    TextStreamSeparator s(' ');
    ts << " [fill={"_s << s;
    writeSVGPaintingResource(ts, fillPaintingResource);

    CheckedRef style = renderer.style();
    writeIfNotDefault(ts, "opacity"_s, Style::evaluate<float>(style->fillOpacity()), 1.0f);
    writeIfNotDefault(ts, "fill rule"_s, style->fillRule(), WindRule::NonZero);
    ts << "}]"_s;
}

static void writeSVGStrokePaintingResource(TextStream& ts, const RenderElement& renderer, const LegacyRenderSVGResource& strokePaintingResource, const SVGGraphicsElement& shape)
{
    TextStreamSeparator s(' ');
    ts << " [stroke={"_s << s;
    writeSVGPaintingResource(ts, strokePaintingResource);

    CheckedRef style = renderer.style();

    SVGLengthContext lengthContext(&shape);
    auto zoom = style->usedZoomForLength();
    double dashOffset = lengthContext.valueForLength(style->strokeDashOffset(), zoom);
    double strokeWidth = lengthContext.valueForLength(style->strokeWidth(), zoom);
    auto dashArray = DashArray::map(style->strokeDashArray(), [&](const Style::SVGStrokeDasharrayValue& length) -> DashArrayElement {
        return lengthContext.valueForLength(length, zoom);
    });

    writeIfNotDefault(ts, "opacity"_s, Style::evaluate<float>(style->strokeOpacity()), 1.0f);
    writeIfNotDefault(ts, "stroke width"_s, strokeWidth, 1.0);
    writeIfNotDefault(ts, "miter limit"_s, Style::evaluate<float>(style->strokeMiterLimit()), 4.0f);
    writeIfNotDefault(ts, "line cap"_s, style->capStyle(), LineCap::Butt);
    writeIfNotDefault(ts, "line join"_s, style->joinStyle(), LineJoin::Miter);
    writeIfNotDefault(ts, "dash offset"_s, dashOffset, 0.0);
    if (!dashArray.isEmpty())
        writeNameValuePair(ts, "dash array"_s, dashArray);

    if (RefPtr element = dynamicDowncast<SVGGeometryElement>(shape)) {
        double pathLength = element->pathLength();
        writeIfNotDefault(ts, "path length"_s, pathLength, 0.0);
    }

    ts << "}]"_s;
}

void writeSVGPaintingFeatures(TextStream& ts, const RenderElement& renderer, OptionSet<RenderAsTextFlag>)
{
    CheckedRef style = renderer.style();

    if (!renderer.localTransform().isIdentity() && !renderer.pageSettings().layerBasedSVGEngineEnabled)
        writeNameValuePair(ts, "transform"_s, renderer.localTransform());
    writeIfNotDefault(ts, "image rendering"_s, style->imageRendering(), Style::ComputedStyle::initialImageRendering());
    writeIfNotDefault(ts, "opacity"_s, Style::evaluate<float>(style->opacity()), 1.0f);

    if (auto* shape = dynamicDowncast<LegacyRenderSVGShape>(renderer)) {
        Color fallbackColor;
        if (auto* strokePaintingResource = LegacyRenderSVGResource::strokePaintingResource(const_cast<LegacyRenderSVGShape&>(*shape), style, fallbackColor))
            writeSVGStrokePaintingResource(ts, renderer, *strokePaintingResource, protect(shape->graphicsElement()));

        if (auto* fillPaintingResource = LegacyRenderSVGResource::fillPaintingResource(const_cast<LegacyRenderSVGShape&>(*shape), style, fallbackColor))
            writeSVGFillPaintingResource(ts, renderer, *fillPaintingResource);

        writeIfNotDefault(ts, "clip rule"_s, style->clipRule(), WindRule::NonZero);
    } else if (auto* shape = dynamicDowncast<RenderSVGShape>(renderer)) {
        Color fallbackColor;
        if (auto* strokePaintingResource = LegacyRenderSVGResource::strokePaintingResource(const_cast<RenderSVGShape&>(*shape), style, fallbackColor))
            writeSVGStrokePaintingResource(ts, renderer, *strokePaintingResource, protect(shape->graphicsElement()));

        if (auto* fillPaintingResource = LegacyRenderSVGResource::fillPaintingResource(const_cast<RenderSVGShape&>(*shape), style, fallbackColor))
            writeSVGFillPaintingResource(ts, renderer, *fillPaintingResource);

        writeIfNotDefault(ts, "clip rule"_s, style->clipRule(), WindRule::NonZero);
    }

    auto writeMarker = [&](ASCIILiteral name, const Style::SVGMarkerResource& value) {
        RefPtr element = renderer.element();
        if (!element)
            return;

        auto fragment = SVGURIReference::fragmentIdentifierFromIRIString(value, protect(element->document()));
        writeIfNotEmpty(ts, name, fragment);
    };

    writeMarker("start marker"_s, style->markerStart());
    writeMarker("middle marker"_s, style->markerMid());
    writeMarker("end marker"_s, style->markerEnd());
}

static TextStream& writePositionAndStyle(TextStream& ts, const RenderElement& renderer, OptionSet<RenderAsTextFlag> behavior = { })
{
    if (behavior.contains(RenderAsTextFlag::ShowSVGGeometry)) {
        if (auto* box = dynamicDowncast<RenderBox>(renderer))
            ts << ' ' << enclosingIntRect(box->borderBoxRectInContainer());
        ts << " clipped"_s;
    }

    ts << ' ' << enclosingIntRect(renderer.absoluteClippedOverflowRectForTextRepresentation());

    writeSVGPaintingFeatures(ts, renderer, behavior);
    return ts;
}

void writeSVGGraphicsElement(TextStream& ts, const SVGGraphicsElement& svgElement)
{
    SVGLengthContext lengthContext(&svgElement);

    if (auto* element = dynamicDowncast<SVGRectElement>(svgElement)) {
        writeNameValuePair(ts, "x"_s, element->x().value(lengthContext));
        writeNameValuePair(ts, "y"_s, element->y().value(lengthContext));
        writeNameValuePair(ts, "width"_s, element->width().value(lengthContext));
        writeNameValuePair(ts, "height"_s, element->height().value(lengthContext));
    } else if (auto* element = dynamicDowncast<SVGLineElement>(svgElement)) {
        writeNameValuePair(ts, "x1"_s, element->x1().value(lengthContext));
        writeNameValuePair(ts, "y1"_s, element->y1().value(lengthContext));
        writeNameValuePair(ts, "x2"_s, element->x2().value(lengthContext));
        writeNameValuePair(ts, "y2"_s, element->y2().value(lengthContext));
    } else if (auto* element = dynamicDowncast<SVGEllipseElement>(svgElement)) {
        writeNameValuePair(ts, "cx"_s, element->cx().value(lengthContext));
        writeNameValuePair(ts, "cy"_s, element->cy().value(lengthContext));
        writeNameValuePair(ts, "rx"_s, element->rx().value(lengthContext));
        writeNameValuePair(ts, "ry"_s, element->ry().value(lengthContext));
    } else if (auto* element = dynamicDowncast<SVGCircleElement>(svgElement)) {
        writeNameValuePair(ts, "cx"_s, element->cx().value(lengthContext));
        writeNameValuePair(ts, "cy"_s, element->cy().value(lengthContext));
        writeNameValuePair(ts, "r"_s, element->r().value(lengthContext));
    } else if (auto* element = dynamicDowncast<SVGPolyElement>(svgElement))
        writeNameAndQuotedValue(ts, "points"_s, protect(element->points())->valueAsString());
    else if (auto* element = dynamicDowncast<SVGPathElement>(svgElement)) {
        String pathString;
        // FIXME: We should switch to UnalteredParsing here - this will affect the path dumping output of dozens of tests.
        buildStringFromByteStream(element->pathByteStream(), pathString, NormalizedParsing);
        writeNameAndQuotedValue(ts, "data"_s, pathString);
    } else
        ASSERT_NOT_REACHED();
}

static TextStream& operator<<(TextStream& ts, const LegacyRenderSVGShape& shape)
{
    writePositionAndStyle(ts, shape);
    writeSVGGraphicsElement(ts, protect(shape.graphicsElement()));
    return ts;
}

static void writeRenderSVGTextBox(TextStream& ts, const RenderSVGText& text)
{
    auto box = InlineIterator::firstRootInlineBoxFor(text);
    if (!box)
        return;

    ts << ' ' << enclosingIntRect(FloatRect(text.location(), box->blockStartRelativePhysicalRect().size()));
    
    // FIXME: Remove this hack, once the new text layout engine is completly landed. We want to preserve the old layout test results for now.
    ts << " contains 1 chunk(s)"_s;

    if (CheckedPtr parent = text.parent()) {
        auto color = protect(text.style())->visitedDependentColor();
        if (protect(parent->style())->visitedDependentColor() != color)
            writeNameValuePair(ts, "color"_s, serializationForRenderTreeAsText(color));
    }
}

static inline void writeSVGTextBox(TextStream& ts, const InlineIterator::SVGTextBox& textBox)
{
    auto& fragments = textBox.textFragments();
    if (fragments.isEmpty())
        return;

    CheckedRef style = textBox.renderer().style();
    String text = textBox.renderer().text();

    TextStream::IndentScope indentScope(ts);

    Borrow borrowedFragments { fragments };
    unsigned fragmentsSize = borrowedFragments->size();
    for (unsigned i = 0; i < fragmentsSize; ++i) {
        auto& fragment = borrowedFragments->at(i);
        ts << indent;

        unsigned startOffset = fragment.characterOffset;
        unsigned endOffset = fragment.characterOffset + fragment.length;

        // FIXME: Remove this hack, once the new text layout engine is completly landed. We want to preserve the old layout test results for now.
        ts << "chunk 1 "_s;
        auto anchor = style->textAnchor();
        bool isVerticalText = textBox.renderer().writingMode().isVertical();
        if (anchor == TextAnchor::Middle) {
            ts << "(middle anchor"_s;
            if (isVerticalText)
                ts << ", vertical"_s;
            ts << ") "_s;
        } else if (anchor == TextAnchor::End) {
            ts << "(end anchor"_s;
            if (isVerticalText)
                ts << ", vertical"_s;
            ts << ") "_s;
        } else if (isVerticalText)
            ts << "(vertical) "_s;
        startOffset -= textBox.start();
        endOffset -= textBox.start();
        // </hack>

        ts << "text run "_s << i + 1 << " at ("_s << fragment.x << ',' << fragment.y << ')';
        ts << " startOffset "_s << startOffset << " endOffset "_s << endOffset;
        if (isVerticalText)
            ts << " height "_s << fragment.height;
        else
            ts << " width "_s << fragment.width;

        if (!textBox.isLeftToRightDirection())
            ts << " RTL"_s;

        ts << ": "_s << quoteAndEscapeNonPrintables(text.substring(fragment.characterOffset, fragment.length)) << '\n';
    }
}

static inline void writeSVGTextBoxes(TextStream& ts, const RenderSVGInlineText& text)
{
    for (auto& box : InlineIterator::svgTextBoxesFor(text))
        writeSVGTextBox(ts, box);
}

enum class WriteIndentOrNot : bool { No, Yes };

static void writeStandardPrefix(TextStream& ts, const RenderObject& object, OptionSet<RenderAsTextFlag> behavior, WriteIndentOrNot writeIndent = WriteIndentOrNot::Yes)
{
    if (writeIndent == WriteIndentOrNot::Yes)
        ts << indent;

    ts << object.renderName().characters();

    if (behavior.contains(RenderAsTextFlag::ShowAddresses))
        ts << ' ' << &object;

    if (object.node())
        ts << " {"_s << protect(object.node())->nodeName() << '}';

    writeDebugInfo(ts, object, behavior);
}

static void writeChildren(RenderTreeTextWriter& writer, const RenderElement& parent, OptionSet<RenderAsTextFlag> behavior)
{
    auto& ts = writer.stream();
    TextStream::IndentScope indentScope(ts);

    for (CheckedRef child : childrenOfType<RenderObject>(parent)) {
        if (parent.pageSettings().layerBasedSVGEngineEnabled && child->hasLayer())
            continue;
        write(writer, child, behavior);
    }
}

static inline void writeCommonGradientProperties(TextStream& ts, SVGSpreadMethodType spreadMethod, const AffineTransform& gradientTransform, SVGUnitTypes::SVGUnitType gradientUnits)
{
    writeNameValuePair(ts, "gradientUnits"_s, gradientUnits);

    if (spreadMethod != SVGSpreadMethodPad)
        ts << " [spreadMethod="_s << spreadMethod << ']';

    if (!gradientTransform.isIdentity())
        ts << " [gradientTransform="_s << gradientTransform << ']';
}

void writeSVGResourceContainer(RenderTreeTextWriter& writer, const LegacyRenderSVGResourceContainer& resource, OptionSet<RenderAsTextFlag> behavior)
{
    auto& ts = writer.stream();
    writeStandardPrefix(ts, resource, behavior);

    const AtomString& id = resource.element().getIdAttribute();
    writeNameAndQuotedValue(ts, "id"_s, id);

    switchOnType(resource,
        [&](const LegacyRenderSVGResourceMasker& masker) {
            writeNameValuePair(ts, "maskUnits"_s, masker.maskUnits());
            writeNameValuePair(ts, "maskContentUnits"_s, masker.maskContentUnits());
            ts << '\n';
        },
        [&](const LegacyRenderSVGResourceFilter& filter) {
            writeNameValuePair(ts, "filterUnits"_s, filter.filterUnits());
            writeNameValuePair(ts, "primitiveUnits"_s, filter.primitiveUnits());
            ts << '\n';
            // Creating a placeholder filter which is passed to the builder.
            Ref filterElement = filter.filterElement();
            auto placeholderFilter = SVGFilterRenderer::create(filterElement.ptr(), filterElement, FilterGeometry {
                .referenceBox = { },
                .filterRegion = { },
                .userSpaceOffset = { },
                .scale = { 1, 1 },
            }, FilterRenderingMode::Software, { }, NullGraphicsContext());
            if (placeholderFilter) {
                TextStream::IndentScope indentScope(ts);
                placeholderFilter->externalRepresentation(ts, FilterRepresentation::TestOutput);
            }
        },
        [&](const LegacyRenderSVGResourceClipper& clipper) {
            writeNameValuePair(ts, "clipPathUnits"_s, clipper.clipPathUnits());
            ts << '\n';
        },
        [&](const LegacyRenderSVGResourceMarker& marker) {
            writeNameValuePair(ts, "markerUnits"_s, marker.markerUnits());
            ts << " [ref at "_s << marker.referencePoint() << ']';
            ts << " [angle="_s;
            if (auto angle = marker.angle())
                ts << *angle << "]\n"_s;
            else
                ts << "auto"_s << "]\n"_s;
        },
        [&](const LegacyRenderSVGResourcePattern& pattern) {
            // Dump final results that are used for rendering. No use in asking SVGPatternElement for its patternUnits(), as it may
            // link to other patterns using xlink:href, we need to build the full inheritance chain, aka. collectPatternProperties()
            PatternAttributes attributes;
            pattern.collectPatternAttributes(attributes);

            writeNameValuePair(ts, "patternUnits"_s, attributes.patternUnits());
            writeNameValuePair(ts, "patternContentUnits"_s, attributes.patternContentUnits());

            AffineTransform transform = attributes.patternTransform();
            if (!transform.isIdentity())
                ts << " [patternTransform="_s << transform << ']';
            ts << '\n';
        },
        [&](const LegacyRenderSVGResourceLinearGradient& gradient) {
            // Dump final results that are used for rendering. No use in asking SVGGradientElement for its gradientUnits(), as it may
            // link to other gradients using xlink:href, we need to build the full inheritance chain, aka. collectGradientProperties()
            LinearGradientAttributes attributes;
            protect(gradient.linearGradientElement())->collectGradientAttributes(attributes);
            writeCommonGradientProperties(ts, attributes.spreadMethod(), attributes.gradientTransform(), attributes.gradientUnits());

            ts << " [start="_s << gradient.startPoint(attributes) << "] [end="_s << gradient.endPoint(attributes) << "]\n"_s;
        },
        [&](const LegacyRenderSVGResourceRadialGradient& gradient) {
            // Dump final results that are used for rendering. No use in asking SVGGradientElement for its gradientUnits(), as it may
            // link to other gradients using xlink:href, we need to build the full inheritance chain, aka. collectGradientProperties()
            RadialGradientAttributes attributes;
            protect(gradient.radialGradientElement())->collectGradientAttributes(attributes);
            writeCommonGradientProperties(ts, attributes.spreadMethod(), attributes.gradientTransform(), attributes.gradientUnits());

            FloatPoint focalPoint = gradient.focalPoint(attributes);
            FloatPoint centerPoint = gradient.centerPoint(attributes);
            float radius = gradient.radius(attributes);
            float focalRadius = gradient.focalRadius(attributes);

            ts << " [center="_s << centerPoint << "] [focal="_s << focalPoint << "] [radius="_s << radius << "] [focalRadius="_s << focalRadius << "]\n"_s;
        }
    );
    writeChildren(writer, resource, behavior);
}

void writeSVGContainer(RenderTreeTextWriter& writer, const LegacyRenderSVGContainer& container, OptionSet<RenderAsTextFlag> behavior)
{
    auto& ts = writer.stream();
    // Currently RenderSVGResourceFilterPrimitive has no meaningful output.
    if (container.isRenderOrLegacyRenderSVGResourceFilterPrimitive())
        return;
    writeStandardPrefix(ts, container, behavior);
    writePositionAndStyle(ts, container, behavior);
    ts << '\n';
    writeResources(ts, container, behavior);
    writeChildren(writer, container, behavior);
}

void write(RenderTreeTextWriter& writer, const LegacyRenderSVGRoot& root, OptionSet<RenderAsTextFlag> behavior)
{
    auto& ts = writer.stream();
    writeStandardPrefix(ts, root, behavior);
    writePositionAndStyle(ts, root, behavior);
    ts << '\n';
    writeChildren(writer, root, behavior);
}

void writeSVGText(RenderTreeTextWriter& writer, const RenderSVGText& text, OptionSet<RenderAsTextFlag> behavior)
{
    auto& ts = writer.stream();
    writeStandardPrefix(ts, text, behavior);
    writeRenderSVGTextBox(ts, text);
    ts << '\n';
    writeResources(ts, text, behavior);
    writeChildren(writer, text, behavior);
}

void writeSVGInlineText(TextStream& ts, const RenderSVGInlineText& text, OptionSet<RenderAsTextFlag> behavior)
{
    writeStandardPrefix(ts, text, behavior);
    ts << ' ' << enclosingIntRect(FloatRect(text.firstRunLocation(), text.floatLinesBoundingBox().size())) << '\n';
    writeResources(ts, text, behavior);
    writeSVGTextBoxes(ts, text);
}

void writeSVGImage(TextStream& ts, const LegacyRenderSVGImage& image, OptionSet<RenderAsTextFlag> behavior)
{
    writeStandardPrefix(ts, image, behavior);
    writePositionAndStyle(ts, image, behavior);
    ts << '\n';
    writeResources(ts, image, behavior);
}

void write(TextStream& ts, const LegacyRenderSVGShape& shape, OptionSet<RenderAsTextFlag> behavior)
{
    writeStandardPrefix(ts, shape, behavior);
    ts << shape << '\n';
    writeResources(ts, shape, behavior);
}

void writeSVGGradientStop(TextStream& ts, const RenderSVGGradientStop& stop, OptionSet<RenderAsTextFlag> behavior)
{
    writeStandardPrefix(ts, stop, behavior);

    ts << " [offset="_s << stop.element().offset() << "] [color="_s << protect(stop.element())->stopColorIncludingOpacity() << "]\n"_s;
}

void writeResources(TextStream& ts, const RenderObject& renderer, OptionSet<RenderAsTextFlag> behavior)
{
    // Inline text dumps the resources of its parent.
    CheckedRef style = is<RenderText>(renderer) ? renderer.parent()->style() : renderer.style();

    // FIXME: We want to use SVGResourcesCache to determine which resources are present, instead of quering the resource <-> id cache.
    // For now leave the DRT output as is, but later on we should change this so cycles are properly ignored in the DRT output.
    if (style->hasPositionedMask()) {
        if (RefPtr maskImage = style->maskLayers().usedFirst().image().tryStyleImage()) {
            Ref document = renderer.document();
            auto resourceID = SVGURIReference::fragmentIdentifierFromIRIString(maskImage->url(), document);
            if (CheckedPtr masker = getRenderSVGResourceById<LegacyRenderSVGResourceMasker>(protect(renderer.treeScopeForSVGReferences()), resourceID)) {
                ts << indent << ' ';
                writeNameAndQuotedValue(ts, "masker"_s, resourceID);
                ts << ' ';
                writeStandardPrefix(ts, *masker, behavior, WriteIndentOrNot::No);
                ts << ' ' << masker->resourceBoundingBox(renderer, RepaintRectCalculation::Accurate) << '\n';
            }
        }
    }
    WTF::switchOn(style->clipPath(),
        [&](const Style::ReferencePath& clipPath) {
            auto id = clipPath.fragment();
            if (CheckedPtr clipper = getRenderSVGResourceById<LegacyRenderSVGResourceClipper>(protect(renderer.treeScopeForSVGReferences()), id)) {
                ts << indent << ' ';
                writeNameAndQuotedValue(ts, "clipPath"_s, id);
                ts << ' ';
                writeStandardPrefix(ts, *clipper, behavior, WriteIndentOrNot::No);
                ts << ' ' << clipper->resourceBoundingBox(renderer, RepaintRectCalculation::Accurate) << '\n';
            }
        },
        [&](const auto&) { }
    );
    if (style->filter().size() == 1) {
        WTF::switchOn(style->filter().first(),
            [&](const Style::FilterReference& filterReference) {
                auto& id = filterReference.cachedFragment;
                if (CheckedPtr filter = getRenderSVGResourceById<LegacyRenderSVGResourceFilter>(protect(renderer.treeScopeForSVGReferences()), id)) {
                    ts << indent << ' ';
                    writeNameAndQuotedValue(ts, "filter"_s, id);
                    ts << ' ';
                    writeStandardPrefix(ts, *filter, behavior, WriteIndentOrNot::No);
                    ts << ' ' << filter->resourceBoundingBox(renderer, RepaintRectCalculation::Accurate) << '\n';
                }
            },
            []<CSSValueID C, typename T>(const FunctionNotation<C, T>&) { }
        );
    }
}

} // namespace WebCore
