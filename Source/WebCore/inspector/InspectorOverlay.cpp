/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2019-2021 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InspectorOverlay.h"

#include "AXObjectCacheInlines.h"
#include "AccessibilityObject.h"
#include "CSSGridTemplateListValue.h"
#include "CSSPrimitiveNumericTypes+Serialization.h"
#include "CSSSerializationContext.h"
#include "CSSStyleDeclaration.h"
#include "CSSValuePool.h"
#include "ContainerNodeInlines.h"
#include "DOMCSSNamespace.h"
#include "DOMTokenList.h"
#include "DashArray.h"
#include "DoublePoint.h"
#include "DoubleSize.h"
#include "ElementInlines.h"
#include "FloatLine.h"
#include "FloatPoint.h"
#include "FloatRoundedRect.h"
#include "FloatSize.h"
#include "FontCascadeDescription.h"
#include "FontCascadeInlines.h"
#include "GlyphPainter.h"
#include "GraphicsContext.h"
#include "GridArea.h"
#include "InspectorBackendClient.h"
#include "InspectorDOMAgent.h"
#include "IntPoint.h"
#include "IntRect.h"
#include "IntSize.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "LocalizedStrings.h"
#include "Node.h"
#include "NodeList.h"
#include "NodeRenderStyle.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "PseudoElement.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObject.h"
#include "RenderChildIterator.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderObjectInlines.h"
#include "Settings.h"
#include "StyleExtractor.h"
#include "StyleGridData.h"
#include "StyleGridTrackSizingDirection.h"
#include "StyleResolver.h"
#include "StyleZoomPrimitivesInlines.h"
#include "WritingMode.h"
#include <wtf/Borrow.h>
#include <wtf/MathExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorOverlay);

static constexpr float rulerSize = 15;
static constexpr float rulerLabelSize = 13;
static constexpr float rulerStepIncrement = 50;
static constexpr float rulerStepLength = 8;
static constexpr float rulerSubStepIncrement = 5;
static constexpr float rulerSubStepLength = 5;

enum class Flip : bool { No, Yes };

static bool isInNodeList(const Node& node, const NodeList& list)
{
    for (unsigned i = 0; i < list.length(); ++i) {
        if (&node == list.item(i))
            return true;
    }
    return false;
}

static void truncateWithEllipsis(String& string, size_t length)
{
    if (string.length() > length)
        string = makeString(StringView(string).left(length), horizontalEllipsis);
}

static void contentsQuadToCoordinateSystem(const FrameView* mainView, const LocalFrameView& view, FloatQuad& quad, InspectorOverlay::CoordinateSystem coordinateSystem)
{
    // contentsToRootView() stops at this process's local root, which is the space a frame overlay
    // draws in; convertToRootViewAcrossIsolatedFrames() would map to page space instead.
    quad.setP1(view.contentsToRootView(quad.p1()));
    quad.setP2(view.contentsToRootView(quad.p2()));
    quad.setP3(view.contentsToRootView(quad.p3()));
    quad.setP4(view.contentsToRootView(quad.p4()));

    if (coordinateSystem == InspectorOverlay::CoordinateSystem::View && mainView)
        quad += toIntSize(mainView->scrollPosition());
}

static Element* effectiveElementForNode(Node& node)
{
    if (!is<Element>(node) || !protect(node.document())->frame())
        return nullptr;

    Element* element = nullptr;
    if (is<PseudoElement>(node)) {
        if (Element* hostElement = downcast<PseudoElement>(node).hostElement())
            element = hostElement;
    } else
        element = &downcast<Element>(node);

    return element;
}

static void buildRendererHighlight(RenderObject* renderer, const InspectorOverlay::Highlight::Config& highlightConfig, InspectorOverlay::Highlight& highlight, InspectorOverlay::CoordinateSystem coordinateSystem)
{
    RefPtr containingFrame = protect(renderer->document())->frame();
    if (!containingFrame)
        return;

    highlight.setDataFromConfig(highlightConfig);
    RefPtr containingView = containingFrame->view();
    if (!containingView)
        return;

    // Only read for CoordinateSystem::View, which only the two page-level getHighlight() callers use.
    RefPtr containingPage = containingFrame->page();
    RefPtr mainView = containingPage ? protect(containingPage->mainFrame())->virtualView() : nullptr;

    // (Legacy)RenderSVGRoot should be highlighted through the isBox() code path, all other SVG elements should just dump their absoluteQuads().
    bool isSVGRenderer = renderer->node() && renderer->node()->isSVGElement() && !renderer->isRenderOrLegacyRenderSVGRoot();

    if (isSVGRenderer) {
        highlight.type = InspectorOverlay::Highlight::Type::Rects;
        renderer->absoluteQuads(highlight.quads);
        for (auto& quad : borrow(highlight.quads))
            contentsQuadToCoordinateSystem(mainView, *containingView, quad, coordinateSystem);
    } else if (is<RenderBox>(*renderer) || renderer->isInlineBox()) {
        LayoutRect contentBox;
        LayoutRect paddingBox;
        LayoutRect borderBox;
        LayoutRect marginBox;

        if (is<RenderBox>(*renderer)) {
            auto& renderBox = downcast<RenderBox>(*renderer);

            LayoutBoxExtent margins(renderBox.marginTop(), renderBox.marginRight(), renderBox.marginBottom(), renderBox.marginLeft());
            paddingBox = LayoutRect(renderBox.borderLeft(), renderBox.borderTop(), renderBox.paddingBoxWidth(), renderBox.paddingBoxHeight());
            contentBox = LayoutRect(paddingBox.x() + renderBox.paddingLeft(), paddingBox.y() + renderBox.paddingTop(),
                paddingBox.width() - renderBox.paddingLeft() - renderBox.paddingRight(), paddingBox.height() - renderBox.paddingTop() - renderBox.paddingBottom());
            borderBox = LayoutRect(paddingBox.x() - renderBox.borderLeft(), paddingBox.y() - renderBox.borderTop(),
                paddingBox.width() + renderBox.borderLeft() + renderBox.borderRight(), paddingBox.height() + renderBox.borderTop() + renderBox.borderBottom());
            marginBox = LayoutRect(borderBox.x() - margins.left(), borderBox.y() - margins.top(),
                borderBox.width() + margins.left() + margins.right(), borderBox.height() + margins.top() + margins.bottom());
        } else {
            auto& inlineBox = downcast<RenderBoxModelObject>(*renderer);

            // An inline box's bounding box includes padding and borders, excludes margins.
            borderBox = inlineBox.borderBoxRectInContainer();
            paddingBox = LayoutRect(borderBox.x() + inlineBox.borderLeft(), borderBox.y() + inlineBox.borderTop(),
                borderBox.width() - inlineBox.borderLeft() - inlineBox.borderRight(), borderBox.height() - inlineBox.borderTop() - inlineBox.borderBottom());
            contentBox = LayoutRect(paddingBox.x() + inlineBox.paddingLeft(), paddingBox.y() + inlineBox.paddingTop(),
                paddingBox.width() - inlineBox.paddingLeft() - inlineBox.paddingRight(), paddingBox.height() - inlineBox.paddingTop() - inlineBox.paddingBottom());
            // Ignore marginTop and marginBottom for inlines.
            marginBox = LayoutRect(borderBox.x() - inlineBox.marginLeft(), borderBox.y(),
                borderBox.width() + inlineBox.horizontalMarginExtent(), borderBox.height());
        }

        FloatQuad absContentQuad = renderer->localToAbsoluteQuad(FloatRect(contentBox));
        SUPPRESS_MEMORY_UNSAFE_CAST FloatQuad absPaddingQuad = renderer->localToAbsoluteQuad(FloatRect(paddingBox));
        SUPPRESS_MEMORY_UNSAFE_CAST FloatQuad absBorderQuad = renderer->localToAbsoluteQuad(FloatRect(borderBox));
        SUPPRESS_MEMORY_UNSAFE_CAST FloatQuad absMarginQuad = renderer->localToAbsoluteQuad(FloatRect(marginBox));

        contentsQuadToCoordinateSystem(mainView, *containingView, absContentQuad, coordinateSystem);
        contentsQuadToCoordinateSystem(mainView, *containingView, absPaddingQuad, coordinateSystem);
        contentsQuadToCoordinateSystem(mainView, *containingView, absBorderQuad, coordinateSystem);
        contentsQuadToCoordinateSystem(mainView, *containingView, absMarginQuad, coordinateSystem);

        highlight.type = InspectorOverlay::Highlight::Type::Node;
        highlight.quads.append(absMarginQuad);
        highlight.quads.append(absBorderQuad);
        highlight.quads.append(absPaddingQuad);
        highlight.quads.append(absContentQuad);
    }
}

static void buildNodeHighlight(Node& node, const InspectorOverlay::Highlight::Config& highlightConfig, InspectorOverlay::Highlight& highlight, InspectorOverlay::CoordinateSystem coordinateSystem)
{
    CheckedPtr renderer = node.renderer();
    if (!renderer || renderer->isSkippedContent())
        return;

    buildRendererHighlight(renderer, highlightConfig, highlight, coordinateSystem);
}

static void buildQuadHighlight(const FloatQuad& quad, const InspectorOverlay::Highlight::Config& highlightConfig, InspectorOverlay::Highlight& highlight)
{
    highlight.setDataFromConfig(highlightConfig);
    highlight.type = InspectorOverlay::Highlight::Type::Rects;
    highlight.quads.append(quad);
}

static Path quadToPath(const FloatQuad& quad)
{
    Path path;
    path.moveTo(quad.p1());
    path.addLineTo(quad.p2());
    path.addLineTo(quad.p3());
    path.addLineTo(quad.p4());
    path.closeSubpath();

    return path;
}

static Path quadToPath(const FloatQuad& quad, InspectorOverlay::Highlight::Bounds& bounds)
{
    auto path = quadToPath(quad);
    bounds.unite(path.boundingRect());

    return path;
}

static void drawOutlinedQuadWithClip(GraphicsContext& context, const FloatQuad& quad, const FloatQuad& clipQuad, const Color& fillColor, InspectorOverlay::Highlight::Bounds& bounds)
{
    GraphicsContextStateSaver stateSaver(context);

    context.setFillColor(fillColor);
    context.setStrokeThickness(0);
    context.fillPath(quadToPath(quad, bounds));

    context.setCompositeOperation(CompositeOperator::DestinationOut);
    context.setFillColor(Color::red);
    context.fillPath(quadToPath(clipQuad, bounds));
}

static void drawOutlinedQuad(GraphicsContext& context, const FloatQuad& quad, const Color& fillColor, const Color& outlineColor, InspectorOverlay::Highlight::Bounds& bounds)
{
    Path path = quadToPath(quad, bounds);

    GraphicsContextStateSaver stateSaver(context);

    context.setStrokeThickness(2);

    context.clipPath(path);

    context.setFillColor(fillColor);
    context.fillPath(path);

    context.setStrokeColor(outlineColor);
    context.strokePath(path);
}

static void drawFragmentHighlight(GraphicsContext& context, const Vector<FloatQuad>& quads, const InspectorOverlay::Highlight& highlight, InspectorOverlay::Highlight::Bounds& bounds)
{
    FloatQuad marginQuad;
    FloatQuad borderQuad;
    FloatQuad paddingQuad;
    FloatQuad contentQuad;

    size_t size = quads.size();
    if (size >= 1)
        marginQuad = quads[0];
    if (size >= 2)
        borderQuad = quads[1];
    if (size >= 3)
        paddingQuad = quads[2];
    if (size >= 4)
        contentQuad = quads[3];

    if (!marginQuad.boundingBoxIsEmpty() && marginQuad != borderQuad && highlight.marginColor.isVisible())
        drawOutlinedQuadWithClip(context, marginQuad, borderQuad, highlight.marginColor, bounds);

    if (!borderQuad.boundingBoxIsEmpty() && borderQuad != paddingQuad && highlight.borderColor.isVisible())
        drawOutlinedQuadWithClip(context, borderQuad, paddingQuad, highlight.borderColor, bounds);

    if (!paddingQuad.boundingBoxIsEmpty() && paddingQuad != contentQuad && highlight.paddingColor.isVisible())
        drawOutlinedQuadWithClip(context, paddingQuad, contentQuad, highlight.paddingColor, bounds);

    if (!contentQuad.boundingBoxIsEmpty() && (highlight.contentColor.isVisible() || highlight.contentOutlineColor.isVisible()))
        drawOutlinedQuad(context, contentQuad, highlight.contentColor, highlight.contentOutlineColor, bounds);
}

static void drawFragmentHighlight(GraphicsContext& context, Node& node, const InspectorOverlay::Highlight::Config& highlightConfig, InspectorOverlay::Highlight::Bounds& bounds)
{
    InspectorOverlay::Highlight highlight;
    buildNodeHighlight(node, highlightConfig, highlight, InspectorOverlay::CoordinateSystem::Document);
    drawFragmentHighlight(context, highlight.quads, highlight, bounds);
}

template<typename MapPoint>
static Path mapPathPoints(const Path& path, NOESCAPE const MapPoint& mapPoint)
{
    Path newPath;
    path.applyElements([&](const PathElement& pathElement) {
        switch (pathElement.type) {
        case PathElement::Type::MoveToPoint:
            newPath.moveTo(mapPoint(pathElement.points[0]));
            break;

        case PathElement::Type::AddLineToPoint:
            newPath.addLineTo(mapPoint(pathElement.points[0]));
            break;

        case PathElement::Type::AddCurveToPoint:
            newPath.addBezierCurveTo(mapPoint(pathElement.points[0]), mapPoint(pathElement.points[1]), mapPoint(pathElement.points[2]));
            break;

        case PathElement::Type::AddQuadCurveToPoint:
            newPath.addQuadCurveTo(mapPoint(pathElement.points[0]), mapPoint(pathElement.points[1]));
            break;

        case PathElement::Type::CloseSubpath:
            newPath.closeSubpath();
            break;
        }
    });
    return newPath;
}

static std::optional<InspectorOverlay::Highlight::ShapeOutside> buildShapeOutsideHighlight(Node& node)
{
    CheckedPtr renderer = node.renderer();
    if (!renderer || renderer->isSkippedContent() || !is<RenderBox>(renderer))
        return std::nullopt;

    const ShapeOutsideInfo* shapeOutsideInfo = downcast<RenderBox>(renderer.get())->shapeOutsideInfo();
    if (!shapeOutsideInfo)
        return std::nullopt;

    RefPtr containingFrame = protect(node.document())->frame();
    if (!containingFrame)
        return std::nullopt;

    RefPtr containingView = containingFrame->view();
    if (!containingView)
        return std::nullopt;

    // See buildRendererHighlight(): only read under CoordinateSystem::View, which frames never reach.
    RefPtr containingPage = containingFrame->page();
    RefPtr mainView = containingPage ? protect(containingPage->mainFrame())->virtualView() : nullptr;

    LayoutShape::DisplayPaths paths;
    protect(shapeOutsideInfo->computedShape())->buildDisplayPaths(paths);

    InspectorOverlay::Highlight::ShapeOutside shapeOutside;

    if (paths.shape.isEmpty()) {
        LayoutRect shapeBounds = shapeOutsideInfo->computedShapePhysicalBoundingBox();
        FloatQuad shapeQuad = renderer->localToAbsoluteQuad(FloatRect(shapeBounds));
        contentsQuadToCoordinateSystem(mainView, *containingView, shapeQuad, InspectorOverlay::CoordinateSystem::Document);
        shapeOutside.boundingQuad = shapeQuad;
        return shapeOutside;
    }

    const auto localToRoot = [&](const FloatPoint& point) {
        return containingView->contentsToRootView(renderer->localToAbsolute(shapeOutsideInfo->shapeToRendererPoint(point)));
    };

    if (paths.marginShape.length())
        shapeOutside.marginPath = mapPathPoints(paths.marginShape, localToRoot);

    shapeOutside.shapePath = mapPathPoints(paths.shape, localToRoot);
    return shapeOutside;
}

static void drawShapeHighlight(GraphicsContext& context, const InspectorOverlay::Highlight::ShapeOutside& shapeOutside, InspectorOverlay::Highlight::Bounds& bounds)
{
    static constexpr auto shapeHighlightColor = SRGBA<uint8_t> { 96, 82, 127, 204 };

    if (shapeOutside.boundingQuad) {
        drawOutlinedQuad(context, *shapeOutside.boundingQuad, shapeHighlightColor, Color::transparentBlack, bounds);
        return;
    }

    if (shapeOutside.marginPath) {
        bounds.unite(shapeOutside.marginPath->boundingRect());

        GraphicsContextStateSaver stateSaver(context);

        constexpr auto shapeMarginHighlightColor = SRGBA<uint8_t> { 96, 82, 127, 153 };
        context.setFillColor(shapeMarginHighlightColor);
        context.fillPath(*shapeOutside.marginPath);
    }

    bounds.unite(shapeOutside.shapePath.boundingRect());

    GraphicsContextStateSaver stateSaver(context);

    context.setFillColor(shapeHighlightColor);
    context.fillPath(shapeOutside.shapePath);
}

static void drawShapeHighlight(GraphicsContext& context, Node& node, InspectorOverlay::Highlight::Bounds& bounds)
{
    if (auto shapeOutside { buildShapeOutsideHighlight(node) })
        drawShapeHighlight(context, *shapeOutside, bounds);
}

static Vector<InspectorOverlayLabel::Content> elementTitleContents(Node&);

// A highlighted quad is in its own frame's view, and everything else is in the local root's view.
static void mapToMainFrameView(InspectorOverlay::Highlight& highlight, const LocalFrameView& localRootView, const LocalFrameView& quadView)
{
    const auto mapPoint = [localRootView = Ref { localRootView }](const FloatPoint& point) {
        return localRootView->convertToRootViewAcrossIsolatedFrames(point);
    };

    const auto mapQuad = [&](FloatQuad& quad) {
        quad = localRootView.convertToRootViewAcrossIsolatedFrames(quad);
    };

    const auto mapQuads = [&](Vector<FloatQuad>& quads) {
        for (auto& quad : borrow(quads))
            mapQuad(quad);
    };

    const auto mapLabels = [&](Vector<InspectorOverlayLabel>& labels) {
        for (auto& label : borrow(labels))
            label.setLocation(mapPoint(label.location()));
    };

    const auto mapGridOverlay = [&](InspectorOverlay::Highlight::GridHighlightOverlay& gridOverlay) {
        for (auto& gridLine : borrow(gridOverlay.gridLines))
            gridLine = { mapPoint(gridLine.start()), mapPoint(gridLine.end()) };
        mapQuads(gridOverlay.gaps);
        for (auto& area : borrow(gridOverlay.areas))
            mapQuad(area.quad);
        mapLabels(gridOverlay.labels);
    };

    const auto mapFlexOverlay = [&](InspectorOverlay::Highlight::FlexHighlightOverlay& flexOverlay) {
        mapQuad(flexOverlay.containerBounds);
        mapQuads(flexOverlay.itemBounds);
        mapQuads(flexOverlay.mainAxisGaps);
        mapQuads(flexOverlay.mainAxisSpaceBetweenItemsAndGaps);
        mapQuads(flexOverlay.spaceBetweenItemsAndCrossAxisSpace);
        mapQuads(flexOverlay.crossAxisGaps);
        mapLabels(flexOverlay.labels);
    };

    for (auto& quad : borrow(highlight.quads))
        quad = quadView.convertToRootViewAcrossIsolatedFrames(quad);

    for (auto& nodeInfo : borrow(highlight.nodeInfos)) {
        mapQuads(nodeInfo.quads);

        if (auto& shapeOutside { nodeInfo.shapeOutside }) {
            if (shapeOutside->boundingQuad)
                mapQuad(*shapeOutside->boundingQuad);
            if (shapeOutside->marginPath)
                shapeOutside->marginPath = mapPathPoints(*shapeOutside->marginPath, mapPoint);
            shapeOutside->shapePath = mapPathPoints(shapeOutside->shapePath, mapPoint);
        }

        if (nodeInfo.gridHighlightOverlay)
            mapGridOverlay(*nodeInfo.gridHighlightOverlay);
        if (nodeInfo.flexHighlightOverlay)
            mapFlexOverlay(*nodeInfo.flexHighlightOverlay);
    }

    for (auto& gridOverlay : borrow(highlight.gridHighlightOverlays))
        mapGridOverlay(gridOverlay);

    for (auto& flexOverlay : borrow(highlight.flexHighlightOverlays))
        mapFlexOverlay(flexOverlay);
}

InspectorOverlay::InspectorOverlay(InspectorOverlayOwner& owner)
    : m_owner(owner)
    , m_paintRectUpdateTimer(*this, &InspectorOverlay::updatePaintRectsTimerFired)
{
}

InspectorOverlay::~InspectorOverlay() = default;

void InspectorOverlay::ref() const
{
    m_owner->overlayOwnerRef();
}

void InspectorOverlay::deref() const
{
    m_owner->overlayOwnerDeref();
}

Page* InspectorOverlay::page() const
{
    return m_owner->overlayOwnerPage();
}

LocalFrame* InspectorOverlay::frameForGeometry() const
{
    // localMainFrame(), not localMainOrRootFrame(): the page overlay must not draw against a
    // subframe's geometry, matching PageOverlay::frameForGeometry() that this is named after.
    if (LocalFrame* ownerFrame = m_owner->overlayOwnerFrame())
        return &ownerFrame->rootFrame();

    Page* page = this->page();
    return page ? page->localMainFrame() : nullptr;
}

void InspectorOverlay::paint(GraphicsContext& context)
{
    if (!shouldShowOverlay())
        return;

    // Null when the frame has no view, or this process's main frame is remote.
    RefPtr geometryFrame = frameForGeometry();
    RefPtr pageView = geometryFrame ? geometryFrame->virtualView() : nullptr;
    if (!pageView)
        return;

    auto viewportSize = pageView->sizeForVisibleContent();
    RefPtr highlightNodeList = m_highlightNodeList;

    // Everything below emits root-view coordinates, but a frame overlay paints into an
    // OverlayType::Document surface positioned at the contents origin, so it receives contents
    // coordinates. Undo contentsToView(), which subtracts documentScrollPositionRelativeToViewOrigin()
    // -- and is a no-op when scrolling is delegated, so this must be too. PageOverlay::drawRect() has
    // already translated by scrollOrigin(), which is part of that same conversion and must not be
    // re-applied here. Must precede the clearRect below, which is also viewport-relative.
    // FIXME: Remove once frame overlays on other ports can use OverlayType::View, which
    // needs a per-frame view-overlay root layer and attachViewOverlayGraphicsLayer() to stop hardcoding the
    // main frame. macOS draws frame highlights in the UI process instead, see drawFrameHighlight().
    GraphicsContextStateSaver documentSurfaceStateSaver(context);
    if (isFrameScoped() && !pageView->delegatesScrollingToNativeView())
        context.translate(pageView->documentScrollPositionRelativeToViewOrigin() - pageView->scrollOrigin());

    // Without the translate this draws in contents coordinates, so offset viewport bounds by the
    // scroll position, as getHighlight() does.
    bool offsetBoundsByScroll { isFrameScoped() && pageView->delegatesScrollingToNativeView() };

    context.clearRect({ offsetBoundsByScroll ? FloatPoint { pageView->scrollPosition() } : FloatPoint::zero(), viewportSize });

    GraphicsContextStateSaver stateSaver(context);

    if (m_indicating) {
        GraphicsContextStateSaver stateSaver(context);

        constexpr auto indicatingColor = SRGBA<uint8_t> { 111, 168, 220, 168 };
        context.setFillColor(indicatingColor);
        context.fillRect({ FloatPoint::zero(), viewportSize });
    }

    RulerExclusion rulerExclusion;

    if (m_highlightQuad) {
        auto quadRulerExclusion = drawQuadHighlight(context, *m_highlightQuad);
        rulerExclusion.bounds.unite(quadRulerExclusion.bounds);
    }

    if (RefPtr highlightNodeList = m_highlightNodeList) {
        for (unsigned i = 0; i < highlightNodeList->length(); ++i) {
            if (RefPtr node = highlightNodeList->item(i)) {
                auto nodeRulerExclusion = drawNodeHighlight(context, *node);
                rulerExclusion.bounds.unite(nodeRulerExclusion.bounds);

                if (m_nodeGridOverlayConfig) {
                    if (auto gridHighlightOverlay = buildGridOverlay({ *node, *m_nodeGridOverlayConfig }, offsetBoundsByScroll))
                        drawGridOverlay(context, *gridHighlightOverlay);
                }

                if (m_nodeFlexOverlayConfig) {
                    if (auto flexHighlightOverlay = buildFlexOverlay({ *node, *m_nodeFlexOverlayConfig }))
                        drawFlexOverlay(context, *flexHighlightOverlay);
                }
            }
        }
    }

    if (m_highlightNode) {
        auto nodeRulerExclusion = drawNodeHighlight(context, protect(*m_highlightNode));
        rulerExclusion.bounds.unite(nodeRulerExclusion.bounds);
        rulerExclusion.titlePath = nodeRulerExclusion.titlePath;

        if (m_nodeGridOverlayConfig) {
            if (auto gridHighlightOverlay = buildGridOverlay({ *m_highlightNode, *m_nodeGridOverlayConfig }, offsetBoundsByScroll))
                drawGridOverlay(context, *gridHighlightOverlay);
        }

        if (m_nodeFlexOverlayConfig) {
            if (auto flexHighlightOverlay = buildFlexOverlay({ *m_highlightNode, *m_nodeFlexOverlayConfig }))
                drawFlexOverlay(context, *flexHighlightOverlay);
        }
    }

    for (const InspectorOverlay::Grid& gridOverlay : copy(m_activeGridOverlays)) {
        if (m_nodeGridOverlayConfig && gridOverlay.gridNode) {
            if (highlightNodeList && isInNodeList(protect(*gridOverlay.gridNode), *highlightNodeList))
                continue;
            if (gridOverlay.gridNode == m_highlightNode.get())
                continue;
        }

        if (auto gridHighlightOverlay = buildGridOverlay(gridOverlay, offsetBoundsByScroll))
            drawGridOverlay(context, *gridHighlightOverlay);
    }

    for (const InspectorOverlay::Flex& flexOverlay : copy(m_activeFlexOverlays)) {
        if (m_nodeFlexOverlayConfig && flexOverlay.flexNode) {
            if (highlightNodeList && isInNodeList(protect(*flexOverlay.flexNode), *highlightNodeList))
                continue;
            if (flexOverlay.flexNode == m_highlightNode.get())
                continue;
        }

        if (auto flexHighlightOverlay = buildFlexOverlay(flexOverlay))
            drawFlexOverlay(context, *flexHighlightOverlay);
    }

    if (!m_paintRects.isEmpty())
        drawPaintRects(context, m_paintRects);

    if (drawsRulerBars())
        drawRulers(context, rulerExclusion);
}

auto InspectorOverlay::buildNodeInfo(Node& node, const LocalFrameView& localRootView) -> Highlight::NodeInfo
{
    Highlight nodeHighlight;
    buildNodeHighlight(node, m_nodeHighlightConfig, nodeHighlight, CoordinateSystem::Document);

    Highlight::NodeInfo nodeInfo;
    nodeInfo.quads = WTF::move(nodeHighlight.quads);
    if (m_nodeHighlightConfig.showInfo) {
        nodeInfo.shapeOutside = buildShapeOutsideHighlight(node);
        nodeInfo.titleContents = elementTitleContents(node);
    }

    // Kept with the node, since paint() draws them right after it.
    if (m_nodeGridOverlayConfig) {
        constexpr bool offsetBoundsByScroll = false;
        nodeInfo.gridHighlightOverlay = buildGridOverlay({ node, *m_nodeGridOverlayConfig }, offsetBoundsByScroll, &localRootView);
    }
    if (m_nodeFlexOverlayConfig)
        nodeInfo.flexHighlightOverlay = buildFlexOverlay({ node, *m_nodeFlexOverlayConfig });

    return nodeInfo;
}

void InspectorOverlay::getHighlight(InspectorOverlay::Highlight& highlight, InspectorOverlay::CoordinateSystem coordinateSystem)
{
    bool showRulers = shouldDrawRulers();
    if (!m_highlightNode && !m_highlightQuad && !m_highlightNodeList && !m_activeGridOverlays.size() && !m_activeFlexOverlays.size() && !showRulers)
        return;

    bool isMainFrameView { coordinateSystem == CoordinateSystem::MainFrameView };
    RefPtr<LocalFrameView> quadView;
    RefPtr<LocalFrameView> localRootView;
    if (isMainFrameView) {
        ASSERT(isFrameScoped());
        // Not frameForGeometry(), which falls back to the main frame if there is no owner frame.
        RefPtr ownerFrame { m_owner->overlayOwnerFrame() };
        quadView = ownerFrame ? ownerFrame->view() : nullptr;
        localRootView = ownerFrame ? ownerFrame->rootFrame().view() : nullptr;
        if (!quadView || !localRootView)
            return;
    }

    RefPtr highlightNodeList = m_highlightNodeList;
    bool offsetBoundsByScroll { !isMainFrameView };

    highlight.type = InspectorOverlay::Highlight::Type::None;
    if (m_highlightNode && isMainFrameView) {
        highlight.setDataFromConfig(m_nodeHighlightConfig);
        highlight.type = InspectorOverlay::Highlight::Type::Node;
        highlight.nodeInfos.append(buildNodeInfo(protect(*m_highlightNode), *localRootView));
    } else if (m_highlightNode) {
        buildNodeHighlight(protect(*m_highlightNode), m_nodeHighlightConfig, highlight, coordinateSystem);

        if (m_nodeGridOverlayConfig) {
            if (auto gridHighlightOverlay = buildGridOverlay({ *m_highlightNode, *m_nodeGridOverlayConfig }, offsetBoundsByScroll))
                highlight.gridHighlightOverlays.append(*gridHighlightOverlay);
        }

        if (m_nodeFlexOverlayConfig) {
            if (auto flexHighlightOverlay = buildFlexOverlay({ *m_highlightNode, *m_nodeFlexOverlayConfig }))
                highlight.flexHighlightOverlays.append(*flexHighlightOverlay);
        }
    } else if (RefPtr highlightNodeList = m_highlightNodeList) {
        highlight.setDataFromConfig(m_nodeHighlightConfig);
        for (unsigned i = 0; i < highlightNodeList->length(); ++i) {
            RefPtr node = highlightNodeList->item(i);

            if (isMainFrameView) {
                highlight.nodeInfos.append(buildNodeInfo(*node, *localRootView));
                continue;
            }

            InspectorOverlay::Highlight nodeHighlight;
            buildNodeHighlight(*node, m_nodeHighlightConfig, nodeHighlight, coordinateSystem);
            if (nodeHighlight.type == InspectorOverlay::Highlight::Type::Node)
                highlight.quads.appendVector(nodeHighlight.quads);

            if (m_nodeGridOverlayConfig) {
                if (auto gridHighlightOverlay = buildGridOverlay({ *node, *m_nodeGridOverlayConfig }, offsetBoundsByScroll))
                    highlight.gridHighlightOverlays.append(*gridHighlightOverlay);
            }

            if (m_nodeFlexOverlayConfig) {
                if (auto flexHighlightOverlay = buildFlexOverlay({ *node, *m_nodeFlexOverlayConfig }))
                    highlight.flexHighlightOverlays.append(*flexHighlightOverlay);
            }
        }
        highlight.type = InspectorOverlay::Highlight::Type::NodeList;
    } else if (m_highlightQuad) {
        highlight.type = InspectorOverlay::Highlight::Type::Rects;
        buildQuadHighlight(*m_highlightQuad, m_quadHighlightConfig, highlight);
    }

    for (const InspectorOverlay::Grid& gridOverlay : copy(m_activeGridOverlays)) {
        if (m_nodeGridOverlayConfig && gridOverlay.gridNode) {
            if (highlightNodeList && isInNodeList(protect(*gridOverlay.gridNode), *highlightNodeList))
                continue;
            if (gridOverlay.gridNode == m_highlightNode.get())
                continue;
        }

        if (auto gridHighlightOverlay = buildGridOverlay(gridOverlay, offsetBoundsByScroll, localRootView.get()))
            highlight.gridHighlightOverlays.append(*gridHighlightOverlay);
    }

    for (const InspectorOverlay::Flex& flexOverlay : copy(m_activeFlexOverlays)) {
        if (m_nodeFlexOverlayConfig && flexOverlay.flexNode) {
            if (highlightNodeList && isInNodeList(protect(*flexOverlay.flexNode), *highlightNodeList))
                continue;
            if (flexOverlay.flexNode == m_highlightNode.get())
                continue;
        }

        if (auto flexHighlightOverlay = buildFlexOverlay(flexOverlay))
            highlight.flexHighlightOverlays.append(*flexHighlightOverlay);
    }

    if (showRulers) {
        Highlight::Bounds bounds;
        Vector<Highlight::Bounds> boundsForGuides;

        if (highlight.type == Highlight::Type::NodeList) {
            ASSERT(!(highlight.quads.size() % 4));
            for (size_t i = 0; i < highlight.quads.size(); i += 4) {
                Highlight::Bounds boundsForNode;
                for (size_t j = i; j < i + 4; ++j)
                    boundsForNode.unite(highlight.quads[j].boundingBox());
                bounds.unite(boundsForNode);
                boundsForGuides.append(boundsForNode);
            }
        } else if (!highlight.quads.isEmpty()) {
            for (auto& quad : highlight.quads)
                bounds.unite(quad.boundingBox());
            boundsForGuides.append(bounds);
        }

        if (auto rulerData = buildRulerData(bounds)) {
            rulerData->boundsForGuides = WTF::move(boundsForGuides);
            highlight.rulerData = WTF::move(rulerData);
        }
    }

    if (localRootView) {
        highlight.showRulers = m_showRulersForNodeHighlight;
        mapToMainFrameView(highlight, *localRootView, *quadView);
    }
}

void InspectorOverlay::hideHighlight()
{
    m_highlightNode = nullptr;
    m_highlightNodeList = nullptr;
    m_nodeHighlightConfig = { };
    m_nodeGridOverlayConfig = std::nullopt;
    m_nodeFlexOverlayConfig = std::nullopt;
    m_showRulersForNodeHighlight = false;

    m_highlightQuad = nullptr;
    m_quadHighlightConfig = { };

    update();
}

void InspectorOverlay::highlightNodeList(RefPtr<NodeList>&& nodes, const InspectorOverlay::Highlight::Config& highlightConfig, const std::optional<Grid::Config>& gridOverlayConfig, const std::optional<Flex::Config>& flexOverlayConfig, bool showRulers)
{
    m_highlightNode = nullptr;
    m_highlightNodeList = WTF::move(nodes);
    m_nodeHighlightConfig = highlightConfig;
    m_nodeGridOverlayConfig = gridOverlayConfig;
    m_nodeFlexOverlayConfig = flexOverlayConfig;
    m_showRulersForNodeHighlight = showRulers;
    update();
}

void InspectorOverlay::highlightNode(Node* node, const InspectorOverlay::Highlight::Config& highlightConfig, const std::optional<Grid::Config>& gridOverlayConfig, const std::optional<Flex::Config>& flexOverlayConfig, bool showRulers)
{
    m_highlightNode = node;
    m_highlightNodeList = nullptr;
    m_nodeHighlightConfig = highlightConfig;
    m_nodeGridOverlayConfig = gridOverlayConfig;
    m_nodeFlexOverlayConfig = flexOverlayConfig;
    m_showRulersForNodeHighlight = showRulers;
    update();
}

void InspectorOverlay::highlightQuad(std::unique_ptr<FloatQuad> quad, const InspectorOverlay::Highlight::Config& highlightConfig)
{
    // Page coordinates are relative to the geometry frame's own scroll position.
    if (highlightConfig.usePageCoordinates) {
        RefPtr geometryFrame = frameForGeometry();
        if (RefPtr geometryView = geometryFrame ? geometryFrame->virtualView() : nullptr)
            *quad -= toIntSize(geometryView->scrollPosition());
    }

    m_quadHighlightConfig = highlightConfig;
    m_highlightQuad = WTF::move(quad);
    update();
}

Node* InspectorOverlay::highlightedNode() const
{
    return m_highlightNode.get();
}

void InspectorOverlay::didSetSearchingForNode(bool enabled)
{
    if (auto* client = m_owner->overlayOwnerBackendClient())
        client->didSetSearchingForNode(enabled);
}

void InspectorOverlay::setIndicating(bool indicating)
{
    if (m_indicating == indicating)
        return;

    m_indicating = indicating;

    update();
}

bool InspectorOverlay::shouldDrawRulers() const
{
    // Rulers are page-wide, so a frame overlay draws neither them nor their guide lines and insets.
    // On macOS the UI process draws them for a frame highlight, see drawFrameHighlight().
    if (isFrameScoped())
        return false;

    return m_showRulers || m_showRulersForNodeHighlight;
}

bool InspectorOverlay::drawsRulerBars() const
{
    return shouldDrawRulers() && !m_rulerBarsSuppressed;
}

bool InspectorOverlay::shouldShowOverlay() const
{
    // Rulers alone must not install a frame surface that would paint nothing. The page's surface stays while
    // its bars are suppressed, so they hand over to the UI process's bars without a fade.
    if (m_showRulers && !isFrameScoped())
        return true;

    return m_highlightNode
        || m_highlightNodeList
        || m_highlightQuad
        || m_activeGridOverlays.size()
        || m_activeFlexOverlays.size()
        || m_indicating
        || m_showPaintRects;
}

void InspectorOverlay::update()
{
    auto* client = m_owner->overlayOwnerBackendClient();
    if (!client)
        return;

    RefPtr ownerFrame { m_owner->overlayOwnerFrame() };
    RefPtr geometryFrame = frameForGeometry();

    // Dispatch on frame-scoped, not on whether a geometry frame exists, so the page path stays direct.
    if (!shouldShowOverlay()) {
        if (std::exchange(m_isVisible, false)) {
            if (ownerFrame)
                client->hideHighlightForFrame(*ownerFrame);
            else
                client->hideHighlight();
        }
        return;
    }

    // Scoped to the geometry frame: the old main-frame check blocked painting in subframe processes.
    if (!geometryFrame || !geometryFrame->virtualView())
        return;

    m_isVisible = true;
    if (ownerFrame)
        client->highlightFrame(*ownerFrame);
    else
        client->highlight();
}

void InspectorOverlay::setShowPaintRects(bool showPaintRects)
{
    if (m_showPaintRects == showPaintRects)
        return;

    m_showPaintRects = showPaintRects;
    if (!m_showPaintRects) {
        m_paintRects.clear();
        m_paintRectUpdateTimer.stop();
        update();
    }
}

void InspectorOverlay::showPaintRect(const FloatRect& rect)
{
    if (!m_showPaintRects)
        return;

    RefPtr geometryFrame = frameForGeometry();
    RefPtr pageView = geometryFrame ? geometryFrame->virtualView() : nullptr;
    if (!pageView)
        return;

    auto rootRect = pageView->contentsToRootView(enclosingIntRect(rect));

    const auto removeDelay = 250_ms;

    MonotonicTime removeTime = MonotonicTime::now() + removeDelay;
    m_paintRects.append(TimeRectPair(removeTime, rootRect));

    if (!m_paintRectUpdateTimer.isActive()) {
        const Seconds paintRectsUpdateInterval { 32_ms };
        m_paintRectUpdateTimer.startRepeating(paintRectsUpdateInterval);
    }

    update();
}

void InspectorOverlay::setShowRulers(bool showRulers)
{
    if (m_showRulers == showRulers)
        return;

    m_showRulers = showRulers;

    update();
}

void InspectorOverlay::setRulerBarsSuppressed(bool suppressed)
{
    if (m_rulerBarsSuppressed == suppressed)
        return;

    m_rulerBarsSuppressed = suppressed;

    update();
}

bool InspectorOverlay::removeGridOverlayForNode(Node& node)
{
    // Try to remove `node`. Also clear any grid overlays whose WeakPtr<Node, WeakPtrImplWithEventTargetData> has been cleared.
    return m_activeGridOverlays.removeAllMatching([&] (const InspectorOverlay::Grid& gridOverlay) {
        return !gridOverlay.gridNode || gridOverlay.gridNode.get() == &node;
    });
}

ErrorStringOr<void> InspectorOverlay::setGridOverlayForNode(Node& node, const InspectorOverlay::Grid::Config& gridOverlayConfig)
{
    CheckedPtr<RenderObject> renderer = node.renderer();
    if (!is<RenderGrid>(renderer))
        return makeUnexpected("Node does not initiate a grid context"_s);

    removeGridOverlayForNode(node);

    m_activeGridOverlays.append({ node, gridOverlayConfig });

    update();

    return { };
}

ErrorStringOr<void> InspectorOverlay::clearGridOverlayForNode(Node& node)
{
    // Silently succeed if no overlay exists - the frontend may not know the exact overlay type.
    if (removeGridOverlayForNode(node))
        update();

    return { };
}

void InspectorOverlay::clearAllGridOverlays()
{
    m_activeGridOverlays.clear();

    update();
}

bool InspectorOverlay::removeFlexOverlayForNode(Node& node)
{
    // Try to remove `node`. Also clear any grid overlays whose WeakPtr<Node, WeakPtrImplWithEventTargetData> has been cleared.
    return m_activeFlexOverlays.removeAllMatching([&] (const InspectorOverlay::Flex& flexOverlay) {
        return !flexOverlay.flexNode || flexOverlay.flexNode.get() == &node;
    });
}

ErrorStringOr<void> InspectorOverlay::setFlexOverlayForNode(Node& node, const InspectorOverlay::Flex::Config& flexOverlayConfig)
{
    if (!is<RenderFlexibleBox>(node.renderer()))
        return makeUnexpected("Node does not initiate a flex context"_s);

    removeFlexOverlayForNode(node);

    m_activeFlexOverlays.append({ node, flexOverlayConfig });

    update();

    return { };
}

ErrorStringOr<void> InspectorOverlay::clearFlexOverlayForNode(Node& node)
{
    // Silently succeed if no overlay exists - the frontend may not know the exact overlay type.
    if (removeFlexOverlayForNode(node))
        update();

    return { };
}

void InspectorOverlay::clearAllFlexOverlays()
{
    m_activeFlexOverlays.clear();

    update();
}

void InspectorOverlay::updatePaintRectsTimerFired()
{
    MonotonicTime now = MonotonicTime::now();
    bool rectsChanged = false;
    while (!m_paintRects.isEmpty() && m_paintRects.first().first < now) {
        m_paintRects.removeFirst();
        rectsChanged = true;
    }

    if (m_paintRects.isEmpty())
        m_paintRectUpdateTimer.stop();

    if (rectsChanged)
        update();
}

InspectorOverlay::RulerExclusion InspectorOverlay::drawNodeHighlight(GraphicsContext& context, Node& node)
{
    RulerExclusion rulerExclusion;

    drawFragmentHighlight(context, node, m_nodeHighlightConfig, rulerExclusion.bounds);

#if PLATFORM(IOS_FAMILY)
    // Only frame highlights are painted here on iOS. Match page highlights, which the UI process draws
    // without node info; a title in a frame overlay would also be clipped at the iframe's edge.
    bool showInfo { false };
#else
    bool showInfo { m_nodeHighlightConfig.showInfo };
#endif

    if (showInfo)
        drawShapeHighlight(context, node, rulerExclusion.bounds);

    if (shouldDrawRulers())
        drawBounds(context, rulerExclusion.bounds);

    // Ensure that the title information is drawn after the bounds.
    if (showInfo)
        rulerExclusion.titlePath = drawElementTitle(context, node, rulerExclusion.bounds);

    // Note: since grid overlays may cover the entire viewport with little lines, grid overlay bounds
    // are not considered as part of the combined bounds used as the ruler exclusion area.
    
    return rulerExclusion;
}

InspectorOverlay::RulerExclusion InspectorOverlay::drawQuadHighlight(GraphicsContext& context, const FloatQuad& quad)
{
    RulerExclusion rulerExclusion;

    InspectorOverlay::Highlight highlight;
    buildQuadHighlight(quad, m_quadHighlightConfig, highlight);

    if (highlight.quads.size() >= 1) {
        drawOutlinedQuad(context, borrow(highlight.quads)[0], highlight.contentColor, highlight.contentOutlineColor, rulerExclusion.bounds);

        if (shouldDrawRulers())
            drawBounds(context, rulerExclusion.bounds);
    }

    return rulerExclusion;
}

void InspectorOverlay::drawPaintRects(GraphicsContext& context, const Deque<TimeRectPair>& paintRects)
{
    GraphicsContextStateSaver stateSaver(context);

    constexpr auto paintRectsColor = Color::red.colorWithAlphaByte(128);
    context.setFillColor(paintRectsColor);

    for (const TimeRectPair& pair : paintRects)
        context.fillRect(pair.second);
}

std::optional<InspectorOverlay::Highlight::RulerData> InspectorOverlay::buildRulerData(const InspectorOverlay::Highlight::Bounds& bounds) const
{
    if (!shouldDrawRulers())
        return std::nullopt;

    RefPtr page = this->page();
    RefPtr geometryFrame = frameForGeometry();
    if (!page || !geometryFrame)
        return std::nullopt;

    auto pageZoomFactor = geometryFrame->pageZoomFactor();
    if (!Highlight::RulerData::isValidPageZoomFactor(pageZoomFactor))
        return std::nullopt;

    return Highlight::RulerData { bounds, { }, pageZoomFactor, page->settings().sansSerifFontFamily() };
}

std::optional<InspectorOverlay::RulerViewport> InspectorOverlay::rulerViewport() const
{
    ASSERT(!isFrameScoped());
    RefPtr page = this->page();
    RefPtr geometryFrame = frameForGeometry();
    RefPtr pageView = geometryFrame ? geometryFrame->view() : nullptr;
    if (!page || !pageView)
        return std::nullopt;

    return RulerViewport {
        pageView->sizeForVisibleContent(),
        pageView->visualViewportRect().size(),
        pageView->obscuredContentInsets(ScrollView::InsetType::WebCoreOrPlatformInset),
        pageView->delegatesScrollingToNativeView() ? FloatPoint { } : FloatPoint { pageView->visibleContentRect().location() },
        page->pageScaleFactor(),
    };
}

void InspectorOverlay::drawBounds(GraphicsContext& context, const InspectorOverlay::Highlight::Bounds& bounds)
{
    if (auto viewport = rulerViewport())
        drawBounds(context, std::span { &bounds, 1 }, *viewport);
}

FloatRect InspectorOverlay::drawBounds(GraphicsContext& context, std::span<const FloatRect> boundsForGuides, const RulerViewport& viewport)
{
    auto& viewportSize = viewport.size;
    auto& obscuredContentInsets = viewport.obscuredContentInsets;
    Path path;

    for (auto& bounds : boundsForGuides) {
        if (bounds.y() > obscuredContentInsets.top()) {
            path.moveTo({ bounds.x(), bounds.y() });
            path.addLineTo({ bounds.x(), obscuredContentInsets.top() });

            path.moveTo({ bounds.maxX(), bounds.y() });
            path.addLineTo({ bounds.maxX(), obscuredContentInsets.top() });
        }

        if (bounds.maxY() < viewportSize.height()) {
            path.moveTo({ bounds.x(), viewportSize.height() });
            path.addLineTo({ bounds.x(), bounds.maxY() });

            path.moveTo({ bounds.maxX(), viewportSize.height() });
            path.addLineTo({ bounds.maxX(), bounds.maxY() });
        }

        if (bounds.x() > obscuredContentInsets.left()) {
            path.moveTo({ bounds.x(), bounds.y() });
            path.addLineTo({ obscuredContentInsets.left(), bounds.y() });

            path.moveTo({ bounds.x(), bounds.maxY() });
            path.addLineTo({ obscuredContentInsets.left(), bounds.maxY() });
        }

        if (bounds.maxX() < viewportSize.width()) {
            path.moveTo({ bounds.maxX(), bounds.y() });
            path.addLineTo({ viewportSize.width(), bounds.y() });

            path.moveTo({ bounds.maxX(), bounds.maxY() });
            path.addLineTo({ viewportSize.width(), bounds.maxY() });
        }
    }

    if (path.isEmpty())
        return { };

    GraphicsContextStateSaver stateSaver(context);

    context.setStrokeThickness(1);

    constexpr auto boundsColor = Color::red.colorWithAlphaByte(153);
    context.setStrokeColor(boundsColor);

    context.strokePath(path);

    return path.boundingRect();
}

void InspectorOverlay::drawRulers(GraphicsContext& context, const InspectorOverlay::RulerExclusion& rulerExclusion)
{
    auto rulerData = buildRulerData(rulerExclusion.bounds);
    auto viewport = rulerViewport();
    if (!rulerData || !viewport)
        return;

    drawRulers(context, *rulerData, *viewport, rulerExclusion.titlePath);
}

auto InspectorOverlay::drawRulers(GraphicsContext& context, const Highlight::RulerData& rulerData, const RulerViewport& viewport, const Path& titlePath) -> std::optional<DrawnRulers>
{
    constexpr auto rulerBackgroundColor = Color::white.colorWithAlphaByte(153);
    constexpr auto lightRulerColor = Color::black.colorWithAlphaByte(51);
    constexpr auto darkRulerColor = Color::black.colorWithAlphaByte(128);

    float pageFactor = rulerData.pageZoomFactor * viewport.pageScaleFactor;
    if (!Highlight::RulerData::isValidPageZoomFactor(rulerData.pageZoomFactor) || !(pageFactor > 0) || !std::isfinite(pageFactor))
        return std::nullopt;

    auto& bounds = rulerData.bounds;
    auto& obscuredContentInsets = viewport.obscuredContentInsets;
    float scrollX = viewport.scrollOffset.x() * viewport.pageScaleFactor;
    float scrollY = viewport.scrollOffset.y() * viewport.pageScaleFactor;

    const auto zoom = [&] (float value) -> float {
        return value * pageFactor;
    };

    const auto unzoom = [&] (float value) -> float {
        return value / pageFactor;
    };

    const auto multipleBelow = [&] (float value, float step) -> float {
        return value - std::fmod(value, step);
    };

    float width = viewport.size.width() / pageFactor;
    float height = viewport.size.height() / pageFactor;
    float minX = unzoom(scrollX);
    float minY = unzoom(scrollY);
    float maxX = minX + width;
    float maxY = minY + height;
    // Bound the work and keep each tick representable at large scroll offsets.
    constexpr float maxRulerExtent = 100'000;
    constexpr float maxTickCoordinate = 1 << 24;
    if (!(width > 0 && width <= maxRulerExtent && height > 0 && height <= maxRulerExtent)
        || !(minX >= -maxTickCoordinate && minY >= -maxTickCoordinate && maxX <= maxTickCoordinate && maxY <= maxTickCoordinate))
        return std::nullopt;

    bool drawTopEdge = true;
    bool drawLeftEdge = true;

    // Determine which side (top/bottom and left/right) to draw the rulers.
    {
        FloatRect topEdge(obscuredContentInsets.left(), obscuredContentInsets.top(), zoom(width) - obscuredContentInsets.left(), rulerSize);
        FloatRect bottomEdge(obscuredContentInsets.left(), zoom(height) - rulerSize, zoom(width) - obscuredContentInsets.left(), rulerSize);
        drawTopEdge = !bounds.intersects(topEdge) || bounds.intersects(bottomEdge);

        FloatRect rightEdge(zoom(width) - rulerSize, obscuredContentInsets.top(), rulerSize, zoom(height) - obscuredContentInsets.top());
        FloatRect leftEdge(obscuredContentInsets.left(), obscuredContentInsets.top(), rulerSize, zoom(height) - obscuredContentInsets.top());
        drawLeftEdge = !bounds.intersects(leftEdge) || bounds.intersects(rightEdge);
    }

    float cornerX = drawLeftEdge ? obscuredContentInsets.left() : zoom(width) - rulerSize;
    float cornerY = drawTopEdge ? obscuredContentInsets.top() : zoom(height) - rulerSize;

    // Draw backgrounds.
    {
        GraphicsContextStateSaver backgroundStateSaver(context);

        context.setFillColor(rulerBackgroundColor);

        context.fillRect({ cornerX, cornerY, rulerSize, rulerSize });

        if (drawLeftEdge)
            context.fillRect({ cornerX + rulerSize, cornerY, zoom(width) - cornerX - rulerSize, rulerSize });
        else
            context.fillRect({ obscuredContentInsets.left(), cornerY, cornerX - obscuredContentInsets.left(), rulerSize });

        if (drawTopEdge)
            context.fillRect({ cornerX, cornerY + rulerSize, rulerSize, zoom(height) - cornerY - rulerSize });  
        else
            context.fillRect({ cornerX, obscuredContentInsets.top(), rulerSize, cornerY - obscuredContentInsets.top() });
    }

    // Draw lines.
    {
        FontCascadeDescription fontDescription;
        fontDescription.setOneFamily(AtomString { rulerData.fontFamily });
        fontDescription.setUsedSize(10);

        FontCascade font(WTF::move(fontDescription));
        font.update(nullptr);

        GraphicsContextStateSaver lineStateSaver(context);

        context.setFillColor(darkRulerColor);
        context.setStrokeThickness(1);

        // Draw horizontal ruler.
        {
            GraphicsContextStateSaver horizontalRulerStateSaver(context);

            context.translate(obscuredContentInsets.left() - scrollX + 0.5f, cornerY - scrollY);

            for (float x = multipleBelow(minX, rulerSubStepIncrement); x < maxX; x += rulerSubStepIncrement) {
                if (!x && !scrollX)
                    continue;

                Path path;
                path.moveTo({ zoom(x), drawTopEdge ? scrollY : scrollY + rulerSize });

                float lineLength = 0.0f;
                if (std::fmod(x, rulerStepIncrement)) {
                    lineLength = rulerSubStepLength;
                    context.setStrokeColor(lightRulerColor);
                } else {
                    lineLength = std::fmod(x, rulerStepIncrement * 2) ? rulerSubStepLength : rulerStepLength;
                    context.setStrokeColor(darkRulerColor);
                }
                path.addLineTo({ zoom(x), scrollY + (drawTopEdge ? lineLength : rulerSize - lineLength) });

                context.strokePath(path);
            }

            // Draw labels.
            for (float x = multipleBelow(minX, rulerStepIncrement * 2); x < maxX; x += rulerStepIncrement * 2) {
                if (!x && !scrollX)
                    continue;

                GraphicsContextStateSaver verticalLabelStateSaver(context);
                context.translate(zoom(x) + 0.5f, scrollY);
                GlyphPainter::drawText(context, font, TextRun { String::number(x) }, { 2, drawTopEdge ? rulerLabelSize : rulerLabelSize - rulerSize + font.metricsOfPrimaryFont().intHeight() - 1.0f });
            }
        }

        // Draw vertical ruler.
        {
            GraphicsContextStateSaver veritcalRulerStateSaver(context);

            context.translate(cornerX - scrollX, obscuredContentInsets.top() - scrollY + 0.5f);

            for (float y = multipleBelow(minY, rulerSubStepIncrement); y < maxY; y += rulerSubStepIncrement) {
                if (!y && !scrollY)
                    continue;

                Path path;
                path.moveTo({ drawLeftEdge ? scrollX : scrollX + rulerSize, zoom(y) });

                float lineLength = 0.0f;
                if (std::fmod(y, rulerStepIncrement)) {
                    lineLength = rulerSubStepLength;
                    context.setStrokeColor(lightRulerColor);
                } else {
                    lineLength = std::fmod(y, rulerStepIncrement * 2) ? rulerSubStepLength : rulerStepLength;
                    context.setStrokeColor(darkRulerColor);
                }
                path.addLineTo({ scrollX + (drawLeftEdge ? lineLength : rulerSize - lineLength), zoom(y) });

                context.strokePath(path);
            }

            // Draw labels.
            for (float y = multipleBelow(minY, rulerStepIncrement * 2); y < maxY; y += rulerStepIncrement * 2) {
                if (!y && !scrollY)
                    continue;

                GraphicsContextStateSaver horizontalLabelStateSaver(context);
                context.translate(scrollX, zoom(y) + 0.5f);
                context.rotate(drawLeftEdge ? -piOverTwoFloat : piOverTwoFloat);
                GlyphPainter::drawText(context, font, TextRun { String::number(y) }, { 2, drawLeftEdge ? rulerLabelSize : rulerLabelSize - rulerSize });
            }
        }
    }

    DrawnRulers rulers { drawTopEdge, drawLeftEdge, { } };

    // Draw viewport size.
    {
        FontCascadeDescription fontDescription;
        fontDescription.setOneFamily(AtomString { rulerData.fontFamily });
        fontDescription.setUsedSize(12);

        FontCascade font(WTF::move(fontDescription));
        font.update(nullptr);

        rulers.viewportSizeText = makeString(viewport.visualViewportSize.width() / rulerData.pageZoomFactor, "px"_s, ' ', multiplicationSign, ' ', viewport.visualViewportSize.height() / rulerData.pageZoomFactor, "px"_s);
        TextRun viewportTextRun(rulers.viewportSizeText);

        const float margin = 4;
        const float padding = 2;
        const float radius = 4;
        float fontWidth = font.width(viewportTextRun);
        float fontHeight = font.metricsOfPrimaryFont().height();
        FloatRect viewportTextRect(margin, margin, (padding * 2.0f) + fontWidth, (padding * 2.0f) + fontHeight);
        const auto viewportTextRectCenter = viewportTextRect.center();

        GraphicsContextStateSaver viewportSizeStateSaver(context);

        float leftTranslateX = rulerSize;
        float rightTranslateX = 0.0f - (margin * 2.0f) - (padding * 2.0f) - fontWidth;
        float translateX = cornerX + (drawLeftEdge ? leftTranslateX : rightTranslateX);

        float topTranslateY = rulerSize;
        float bottomTranslateY = 0.0f - (margin * 2.0f) - (padding * 2.0f) - fontHeight;
        float translateY = cornerY + (drawTopEdge ? topTranslateY : bottomTranslateY);

        FloatPoint translate(translateX, translateY);
        if (titlePath.contains(viewportTextRectCenter + translate)) {
            // Try the opposite horizontal side.
            float oppositeTranslateX = drawLeftEdge ? zoom(width) + rightTranslateX : obscuredContentInsets.left() + leftTranslateX;
            translate.setX(oppositeTranslateX);

            if (titlePath.contains(viewportTextRectCenter + translate)) {
                translate.setX(translateX);

                // Try the opposite vertical side.
                float oppositeTranslateY = drawTopEdge ? zoom(height) + bottomTranslateY : obscuredContentInsets.top() + topTranslateY;
                translate.setY(oppositeTranslateY);

                if (titlePath.contains(viewportTextRectCenter + translate)) {
                    // Try the opposite corner.
                    translate.setX(oppositeTranslateX);
                }
            }
        }
        context.translate(translate);

        context.fillRoundedRect(FloatRoundedRect(viewportTextRect, CornerRadii(radius)), rulerBackgroundColor);

        context.setFillColor(Color::black);
        GlyphPainter::drawText(context, font, viewportTextRun, { margin +  padding, margin + padding + fontHeight - font.metricsOfPrimaryFont().intDescent() });
    }

    return rulers;
}

NODELETE static bool rendererIsFlexboxItem(RenderObject& renderer)
{
    return is<RenderFlexibleBox>(renderer.parent()) && !renderer.isOutOfFlowPositioned() && !renderer.isExcludedFromNormalLayout();
}

NODELETE static bool rendererIsGridItem(RenderObject& renderer)
{
    if (is<RenderGrid>(renderer.parent()))
        return !renderer.isOutOfFlowPositioned() && !renderer.isExcludedFromNormalLayout();

    return false;
}

static Vector<InspectorOverlayLabel::Content> elementTitleContents(Node& node)
{
    RefPtr element = effectiveElementForNode(node);
    if (!element)
        return { };

    Ref document = node.document();

    CheckedPtr renderer = node.renderer();
    if (!renderer || renderer->isSkippedContent())
        return { };

    String elementTagName = element->nodeName();
    if (!element->document().isXHTMLDocument())
        elementTagName = elementTagName.convertToASCIILowercase();
    truncateWithEllipsis(elementTagName, 50);

    String elementIDValue;
    if (element->hasID()) {
        elementIDValue = makeString('#', DOMCSSNamespace::escape(element->getIdAttribute()));
        truncateWithEllipsis(elementIDValue, 50);
    }

    String elementClassValue;
    if (element->hasClass()) {
        StringBuilder builder;
        Ref classList = element->classList();
        for (size_t i = 0; i < classList->length(); ++i) {
            builder.append('.');
            builder.append(DOMCSSNamespace::escape(classList->item(i)));
        }

        elementClassValue = builder.toString();
        truncateWithEllipsis(elementClassValue, 50);
    }

    String elementPseudoType;
    if (node.isBeforePseudoElement())
        elementPseudoType = "::before"_s;
    else if (node.isAfterPseudoElement())
        elementPseudoType = "::after"_s;

    String elementWidth;
    String elementHeight;
    if (is<RenderBoxModelObject>(renderer)) {
        CheckedPtr modelObject = downcast<RenderBoxModelObject>(renderer.get());
        elementWidth = String::number(Style::unapplyingZoom<int>(roundToInt(modelObject->offsetWidth()), *modelObject));
        elementHeight = String::number(Style::unapplyingZoom<int>(roundToInt(modelObject->offsetHeight()), *modelObject));
    } else {
        // A missing view only costs one line of the tooltip; draw the rest.
        RefPtr containingFrame = document->frame();
        if (RefPtr containingView = containingFrame ? containingFrame->view() : nullptr) {
            IntRect boundingBox = snappedIntRect(containingView->contentsToRootView(renderer->absoluteBoundingBoxRect()));
            elementWidth = String::number(boundingBox.width());
            elementHeight = String::number(boundingBox.height());
        }
    }

    Vector<String> layoutContextBubbleStrings;
    
    if (rendererIsFlexboxItem(*renderer))
        layoutContextBubbleStrings.append(WEB_UI_STRING_KEY("flex item", "flex item (Inspector Element Selection)", "Inspector element selection tooltip text for items inside a Flexbox Container."));
    else if (rendererIsGridItem(*renderer))
        layoutContextBubbleStrings.append(WEB_UI_STRING_KEY("grid item", "grid item (Inspector Element Selection)", "Inspector element selection tooltip text for items inside a Grid Container."));

    if (is<RenderFlexibleBox>(renderer))
        layoutContextBubbleStrings.append(WEB_UI_STRING_KEY("flex", "flex (Inspector Element Selection)", "Inspector element selection tooltip text for Flexbox containers."));
    else if (CheckedPtr renderGrid = dynamicDowncast<RenderGrid>(renderer)) {
        if (renderGrid->isSubgrid())
            layoutContextBubbleStrings.append(WEB_UI_STRING_KEY("subgrid", "subgrid (Inspector Element Selection)", "Inspector element selection tooltip text for Subgrid containers."));
        else if (renderGrid->isGridLanes())
            layoutContextBubbleStrings.append(WEB_UI_STRING_KEY("grid lanes", "grid lanes (Inspector Element Selection)", "Inspector element selection tooltip text for Grid Lanes containers."));
        else
            layoutContextBubbleStrings.append(WEB_UI_STRING_KEY("grid", "grid (Inspector Element Selection)", "Inspector element selection tooltip text for Grid containers."));
    }

    // Need to enable AX to get the computed role.
    WebCore::AXObjectCache::enableAccessibility();

    String elementRole;
    if (CheckedPtr<AXObjectCache> axObjectCache = document->axObjectCache()) {
        if (RefPtr axObject = axObjectCache->getOrCreate(node); axObject && !axObject->isIgnored())
            elementRole = axObject->computedRoleString();
    }

    constexpr auto elementTitleTagColor = SRGBA<uint8_t> { 136, 18, 128 }; // Keep this in sync with XMLViewer.css (.tag)
    constexpr auto elementTitleAttributeValueColor = SRGBA<uint8_t> { 26, 26, 166 }; // Keep this in sync with XMLViewer.css (.attribute-value)
    constexpr auto elementTitleAttributeNameColor = SRGBA<uint8_t> { 153, 69, 0 }; // Keep this in sync with XMLViewer.css (.attribute-name)
    constexpr auto elementTitleRoleBubbleColor = SRGBA<uint8_t> { 170, 13, 145, 48 };
    constexpr auto elementTitleLayoutBubbleColor = Color::gray.colorWithAlphaByte(64);

    Vector<InspectorOverlayLabel::Content> labelContents = {
        { elementTagName, elementTitleTagColor },
        { elementIDValue, elementTitleAttributeValueColor },
        { elementClassValue, elementTitleAttributeNameColor },
        { elementPseudoType, elementTitleTagColor },
        { makeString(emSpace, elementWidth), Color::black },
        { makeString("px "_s, multiplicationSign, " "_s), Color::darkGray },
        { elementHeight, Color::black },
        { "px"_s, Color::darkGray },
    };

    if (!elementRole.isEmpty() || !layoutContextBubbleStrings.isEmpty()) {
        labelContents.append({ "\n"_s, Color::black });

        if (!elementRole.isEmpty())
            labelContents.append({ makeString("Role: "_s, elementRole), Color::black, { InspectorOverlayLabel::Content::Decoration::Type::Bordered, elementTitleRoleBubbleColor } });

        auto isFirstBubble = elementRole.isEmpty();
        for (auto& layoutContextBubbleString : borrow(layoutContextBubbleStrings)) {
            if (!isFirstBubble)
                labelContents.append({ "  "_s, Color::black });
            labelContents.append({ layoutContextBubbleString, Color::black, { InspectorOverlayLabel::Content::Decoration::Type::Bordered, elementTitleLayoutBubbleColor } });
            isFirstBubble = false;
        }
    }

    return labelContents;
}

static InspectorOverlayLabel elementTitleLabel(Vector<InspectorOverlayLabel::Content>&& labelContents, const InspectorOverlay::Highlight::Bounds& bounds, FloatSize viewportSize, const FloatBoxExtent& obscuredContentInsets)
{
    auto expectedLabelSize = InspectorOverlayLabel::expectedSize(labelContents, InspectorOverlayLabel::Arrow::Direction::Up);
    auto boundsCenterX = bounds.center().x();

    float labelX;
    InspectorOverlayLabel::Arrow::Alignment arrowAlignment;
    if (boundsCenterX + (expectedLabelSize.width() / 2) < viewportSize.width()
        && boundsCenterX - (expectedLabelSize.width() / 2) > obscuredContentInsets.left()) {
        labelX = bounds.x() + (bounds.width() / 2);
        arrowAlignment = InspectorOverlayLabel::Arrow::Alignment::Middle;
    } else if (bounds.x() < obscuredContentInsets.left()) {
        labelX = fmax(obscuredContentInsets.left(), boundsCenterX);
        arrowAlignment = InspectorOverlayLabel::Arrow::Alignment::Leading;
    } else if (bounds.maxX() > viewportSize.width()) {
        labelX = fmin(viewportSize.width(), boundsCenterX);
        arrowAlignment = InspectorOverlayLabel::Arrow::Alignment::Trailing;
    } else {
        labelX = boundsCenterX;
        arrowAlignment = boundsCenterX < (viewportSize.width() / 2) ? InspectorOverlayLabel::Arrow::Alignment::Leading : InspectorOverlayLabel::Arrow::Alignment::Trailing;
    }

    float anchorTop = bounds.y();
    float anchorBottom = bounds.maxY();

    float labelY;
    InspectorOverlayLabel::Arrow::Direction arrowDirection;
    if (anchorTop > viewportSize.height()) {
        labelY = viewportSize.height();
        arrowDirection = InspectorOverlayLabel::Arrow::Direction::Down;
    } else if (anchorBottom < obscuredContentInsets.top()) {
        labelY = obscuredContentInsets.top();
        arrowDirection = InspectorOverlayLabel::Arrow::Direction::Up;
    } else if (anchorTop - expectedLabelSize.height() > obscuredContentInsets.top()) {
        labelY = anchorTop;
        arrowDirection = InspectorOverlayLabel::Arrow::Direction::Down;
    } else if (anchorBottom + expectedLabelSize.height() < viewportSize.height()) {
        labelY = anchorBottom;
        arrowDirection = InspectorOverlayLabel::Arrow::Direction::Up;
    } else {
        labelY = obscuredContentInsets.top() + expectedLabelSize.height();
        arrowDirection = InspectorOverlayLabel::Arrow::Direction::Down;
    }

    constexpr auto elementTitleBackgroundColor = SRGBA<uint8_t> { 255, 255, 194 };

    return { WTF::move(labelContents), { labelX, labelY }, elementTitleBackgroundColor, { arrowDirection, arrowAlignment } };
}

static Path drawElementTitleLabel(GraphicsContext& context, InspectorOverlayLabel& label)
{
    constexpr auto elementTitleBorderColor = Color::darkGray;

    GraphicsContextStateSaver stateSaver(context);
    context.setStrokeThickness(1);
    context.setStrokeColor(elementTitleBorderColor);

    return label.draw(context);
}

Path InspectorOverlay::drawElementTitle(GraphicsContext& context, Node& node, const InspectorOverlay::Highlight::Bounds& bounds)
{
    if (bounds.isEmpty())
        return { };

    auto labelContents { elementTitleContents(node) };
    if (labelContents.isEmpty())
        return { };

    RefPtr geometryFrame = frameForGeometry();
    RefPtr pageView = geometryFrame ? geometryFrame->virtualView() : nullptr;
    if (!pageView)
        return { };

    FloatSize viewportSize = pageView->sizeForVisibleContent();
    auto obscuredContentInsets = pageView->obscuredContentInsets(ScrollView::InsetType::WebCoreOrPlatformInset);
    // Only reserve space for rulers that were actually drawn, or the label is displaced by rulerSize.
    if (shouldDrawRulers()) {
        obscuredContentInsets.setTop(obscuredContentInsets.top() + rulerSize);
        obscuredContentInsets.setLeft(obscuredContentInsets.left() + rulerSize);
    }

    // FIXME: For a frame overlay on ports other than macOS, these clamps are against its local root's
    // viewport, so a tooltip for a node near an iframe edge is confined to the iframe instead of the
    // window. macOS draws frame highlights in the UI process against the page, see drawFrameHighlight().

    auto label { elementTitleLabel(WTF::move(labelContents), bounds, viewportSize, obscuredContentInsets) };
    return drawElementTitleLabel(context, label);
}

static InspectorOverlay::RulerViewport rulerViewportForPageGeometry(const InspectorOverlay::PageGeometry& pageGeometry)
{
    return { pageGeometry.viewportSize, pageGeometry.visualViewportSize, pageGeometry.obscuredContentInsets, FloatPoint { pageGeometry.scrollOffset }, pageGeometry.pageScaleFactor };
}

// Show Rulers marks highlighted nodes and rects, as paint() does, but not grid or flex overlays alone.
bool InspectorOverlay::frameHighlightShowsRulers(const Highlight& highlight, bool showRulers)
{
    return highlight.showRulers || (showRulers && highlight.type != Highlight::Type::None);
}

auto InspectorOverlay::drawFrameHighlights(GraphicsContext& context, const Vector<std::reference_wrapper<const Highlight>>& highlights, const PageGeometry& pageGeometry, bool showRulers) -> FrameHighlightsGeometry
{
    FrameHighlightsGeometry geometry;
    std::optional<RulerExclusion> rulerExclusion;
    for (auto& highlight : borrow(highlights))
        geometry.frames.append(drawFrameHighlight(context, highlight.get(), pageGeometry, frameHighlightShowsRulers(highlight.get(), showRulers), rulerExclusion));

    if (rulerExclusion)
        geometry.rulers = drawRulers(context, { rulerExclusion->bounds, { }, pageGeometry.pageZoomFactor, pageGeometry.fontFamily }, rulerViewportForPageGeometry(pageGeometry), rulerExclusion->titlePath);

    return geometry;
}

// Adds to rulerExclusion when showRulers, and drawFrameHighlights() draws the rulers after every highlight.
auto InspectorOverlay::drawFrameHighlight(GraphicsContext& context, const Highlight& highlight, const PageGeometry& pageGeometry, bool showRulers, std::optional<RulerExclusion>& highlightsRulerExclusion) -> FrameHighlightGeometry
{
    FrameHighlightGeometry geometry;

    RulerExclusion* rulerExclusion { nullptr };
    auto titleInsets { pageGeometry.obscuredContentInsets };
    if (showRulers) {
        if (!highlightsRulerExclusion)
            highlightsRulerExclusion.emplace();
        rulerExclusion = &*highlightsRulerExclusion;
        titleInsets.setTop(titleInsets.top() + rulerSize);
        titleInsets.setLeft(titleInsets.left() + rulerSize);
    }

    if (highlight.type == Highlight::Type::Rects && !highlight.quads.isEmpty()) {
        Highlight::Bounds bounds;
        drawOutlinedQuad(context, borrow(highlight.quads)[0], highlight.contentColor, highlight.contentOutlineColor, bounds);

        if (rulerExclusion) {
            drawBounds(context, std::span { &bounds, 1 }, rulerViewportForPageGeometry(pageGeometry));
            rulerExclusion->bounds.unite(bounds);
        }
    }

    for (auto& nodeInfo : borrow(highlight.nodeInfos)) {
        Highlight::Bounds bounds;
        drawFragmentHighlight(context, nodeInfo.quads, highlight, bounds);

        if (nodeInfo.shapeOutside)
            drawShapeHighlight(context, *nodeInfo.shapeOutside, bounds);

        FloatRect guidesBounds;
        if (rulerExclusion)
            guidesBounds = drawBounds(context, std::span { &bounds, 1 }, rulerViewportForPageGeometry(pageGeometry));

        Path titlePath;
        FloatRect titleBounds;
        if (!bounds.isEmpty() && !nodeInfo.titleContents.isEmpty()) {
            auto titleContents { nodeInfo.titleContents };
            auto label { elementTitleLabel(WTF::move(titleContents), bounds, pageGeometry.viewportSize, titleInsets) };
            // InspectorOverlayLabel::draw() returns the path relative to the label's location.
            titlePath = drawElementTitleLabel(context, label);
            titlePath.translate(toFloatSize(label.location()));
            titleBounds = titlePath.boundingRect();
        }

        if (rulerExclusion) {
            rulerExclusion->bounds.unite(bounds);
            if (highlight.type == Highlight::Type::Node && !titlePath.isEmpty())
                rulerExclusion->titlePath = WTF::move(titlePath);
        }

        if (nodeInfo.gridHighlightOverlay)
            drawGridOverlay(context, *nodeInfo.gridHighlightOverlay);

        if (nodeInfo.flexHighlightOverlay)
            drawFlexOverlay(context, *nodeInfo.flexHighlightOverlay);

        geometry.nodes.append({ bounds, titleBounds, guidesBounds });
    }

    for (auto& gridHighlightOverlay : borrow(highlight.gridHighlightOverlays))
        drawGridOverlay(context, gridHighlightOverlay);

    for (auto& flexHighlightOverlay : borrow(highlight.flexHighlightOverlays))
        drawFlexOverlay(context, flexHighlightOverlay);

    return geometry;
}

static void drawLayoutPattern(GraphicsContext& context, const FloatQuad& quad, int hatchSpacing, const DashArray& dashes, float dashOffset, Flip flip)
{
    GraphicsContextStateSaver saver(context);
    context.setLineDash(dashes, dashOffset);
    double dashPeriod { 0 };
    for (auto dash : dashes)
        dashPeriod += dash;
    context.clipPath(quadToPath(quad));

    Path hatchPath;

    auto boundingBox = quad.enclosingBoundingBox();

    // Only the parts of lines that can reach the clip are added, so that the work depends on the clip rather than on
    // the quad, which a transform can make arbitrarily large.
    auto visibleRect { intersection(FloatRect { boundingBox }, context.clipBounds()) };
    if (visibleRect.isEmpty())
        return;
    visibleRect.inflate(hatchSpacing);

    // Each hatch line keeps x - y constant, or x + y when flipped.
    auto lineKey = [&](const FloatPoint& point) {
        return flip == Flip::Yes ? static_cast<double>(point.x()) + point.y() : static_cast<double>(point.x()) - point.y();
    };
    auto [minimumVisibleKey, maximumVisibleKey] { std::minmax({ lineKey(visibleRect.minXMinYCorner()), lineKey(visibleRect.maxXMinYCorner()), lineKey(visibleRect.minXMaxYCorner()), lineKey(visibleRect.maxXMaxYCorner()) }) };

    // The visible part starts a whole number of dash periods from the line's start, so that its dashes stay in place.
    // In double, since a transform can make the line far longer than float can place points along it precisely, and
    // only the visible part, which is near the clip, goes back to float.
    auto addVisiblePartOfLine = [&](const DoublePoint& start, const DoublePoint& end) {
        auto delta { end - start };
        double enter { 0 };
        double exit { 1 };
        auto clipToEdge = [&](double direction, double distanceToEdge) {
            if (!direction)
                return distanceToEdge >= 0;
            if (direction < 0)
                enter = std::max(enter, distanceToEdge / direction);
            else
                exit = std::min(exit, distanceToEdge / direction);
            return enter < exit;
        };
        if (!clipToEdge(-delta.width(), start.x() - visibleRect.x()) || !clipToEdge(delta.width(), visibleRect.maxX() - start.x())
            || !clipToEdge(-delta.height(), start.y() - visibleRect.y()) || !clipToEdge(delta.height(), visibleRect.maxY() - start.y()))
            return;

        double length { std::hypot(delta.width(), delta.height()) };
        double startDistance { std::floor(enter * length / dashPeriod) * dashPeriod };
        hatchPath.moveTo(FloatPoint { startDistance > 0 ? start + delta.scaledBy(startDistance / length) : start });
        hatchPath.addLineTo(FloatPoint { exit < 1 ? start + delta.scaledBy(exit) : end });
    };

    // The sides are edges of the bounding box, so this is the side's start plus or minus the distance.
    auto pointAlongSide = [](const FloatLine& side, double distance) {
        DoublePoint start = side.start();
        if (!side.length())
            return start;
        auto direction { side.end() - side.start() };
        return start + DoubleSize { direction.width(), direction.height() }.scaledBy(distance / side.length());
    };

    auto correctedLineForPoints = [&](const FloatPoint& start, const FloatPoint& end) {
        return (flip == Flip::Yes) ? FloatLine(end, start) : FloatLine(start, end);
    };

    // Lines start every hatchSpacing along startSide, from -otherSideLength up to startSide's length, and end
    // otherSideLength further along endSide. Only the ones whose key is visible are added.
    auto addHatchLines = [&](const FloatLine& startSide, const FloatLine& endSide, float otherSideLength) {
        auto keyAtStart { lineKey(startSide.start()) };
        bool keyIncreasesAlongSide { lineKey(startSide.end()) > keyAtStart };
        double firstVisibleDistance { keyIncreasesAlongSide ? minimumVisibleKey - keyAtStart : keyAtStart - maximumVisibleKey };
        double lastVisibleDistance { keyIncreasesAlongSide ? maximumVisibleKey - keyAtStart : keyAtStart - minimumVisibleKey };

        float firstDistance { -otherSideLength };
        double lineCount { std::ceil((static_cast<double>(startSide.length()) - firstDistance) / hatchSpacing) };
        auto firstIndex { static_cast<uint64_t>(std::clamp(std::ceil((firstVisibleDistance - firstDistance) / hatchSpacing), 0.0, lineCount)) };
        auto endIndex { static_cast<uint64_t>(std::clamp(std::floor((lastVisibleDistance - firstDistance) / hatchSpacing) + 1, 0.0, lineCount)) };
        for (auto index = firstIndex; index < endIndex; ++index) {
            double distance { firstDistance + static_cast<double>(index) * hatchSpacing };
            addVisiblePartOfLine(pointAlongSide(startSide, distance), pointAlongSide(endSide, distance + otherSideLength));
        }
    };

    auto topSide = correctedLineForPoints(boundingBox.minXMinYCorner(), boundingBox.maxXMinYCorner());
    auto leftSide = correctedLineForPoints(boundingBox.minXMinYCorner(), boundingBox.minXMaxYCorner());

    // The opposite axis' length is used to determine how far to draw a hatch line in both dimensions, which keeps the lines at a 45deg angle.
    if (topSide.length() > leftSide.length()) {
        auto bottomSide = correctedLineForPoints(boundingBox.minXMaxYCorner(), boundingBox.maxXMaxYCorner());
        // Move across the relative top of the area, starting left of `0, 0` to ensure that the tail of the previous hatch line is drawn while scrolling.
        addHatchLines(topSide, bottomSide, leftSide.length());
    } else {
        auto rightSide = correctedLineForPoints(boundingBox.maxXMinYCorner(), boundingBox.maxXMaxYCorner());
        // Move down the relative left side of the area, starting above `0, 0` to ensure that the tail of the previous hatch line is drawn while scrolling.
        addHatchLines(leftSide, rightSide, topSide.length());
    }

    context.strokePath(hatchPath);
}

static void drawLayoutStippling(GraphicsContext& context, const FloatQuad& quad, float density)
{
    GraphicsContextStateSaver saver(context);
    context.setStrokeThickness(1);
    context.setStrokeStyle(StrokeStyle::DashedStroke);

    drawLayoutPattern(context, quad, density, { 1, density }, 1, Flip::No);
}

static void drawLayoutHatching(GraphicsContext& context, const FloatQuad& quad, Flip flip = Flip::No)
{
    GraphicsContextStateSaver saver(context);
    context.setStrokeThickness(0.5);
    context.setStrokeStyle(StrokeStyle::DashedStroke);

    constexpr auto defaultLayoutHatchSpacing = 12;
    drawLayoutPattern(context, quad, defaultLayoutHatchSpacing, { 2, 2 }, 2, flip);
}

void InspectorOverlay::drawGridOverlay(GraphicsContext& context, const InspectorOverlay::Highlight::GridHighlightOverlay& gridOverlay)
{
    constexpr auto translucentLabelBackgroundColor = Color::white.colorWithAlphaByte(230);

    GraphicsContextStateSaver saver(context);
    context.setStrokeThickness(1);
    context.setStrokeColor(gridOverlay.color);

    Path gridLinesPath;
    for (auto gridLine : gridOverlay.gridLines) {
        gridLinesPath.moveTo(gridLine.start());
        gridLinesPath.addLineTo(gridLine.end());
    }
    context.strokePath(gridLinesPath);

    for (auto gapQuad : gridOverlay.gaps)
        drawLayoutHatching(context, gapQuad);

    context.setStrokeThickness(3);
    for (auto area : gridOverlay.areas)
        context.strokePath(quadToPath(area.quad));

    // Draw labels on top of all other lines.
    context.setStrokeThickness(1);
    for (auto area : gridOverlay.areas)
        InspectorOverlayLabel(area.name, area.quad.center(), translucentLabelBackgroundColor, { InspectorOverlayLabel::Arrow::Direction::None, InspectorOverlayLabel::Arrow::Alignment::None }).draw(context, area.quad.boundingBox().width());

    for (auto label : gridOverlay.labels)
        label.draw(context);
}

static Vector<String> authoredGridTrackSizes(Node* node, Style::GridTrackSizingDirection direction, unsigned expectedTrackCount)
{
    RefPtr element = dynamicDowncast<StyledElement>(node);
    if (!element)
        return { };

    auto directionCSSPropertyID = direction == Style::GridTrackSizingDirection::Columns ? CSSPropertyID::GridTemplateColumns : CSSPropertyID::GridTemplateRows;
    RefPtr<CSSValue> cssValue;
    if (RefPtr inlineStyle = element->inlineStyle())
        cssValue = inlineStyle->getPropertyCSSValue(directionCSSPropertyID);

    if (!cssValue) {
        auto styleRules = protect(element->styleResolver())->styleRulesForElement(element);
        styleRules.reverse();
        for (auto& styleRule : borrow(styleRules)) {
            cssValue = protect(styleRule.rule->properties())->getPropertyCSSValue(directionCSSPropertyID);
            if (cssValue)
                break;
        }
    }

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=301874 add indication for developers that value originally auto
    if (cssValue && cssValue->hasSubstitutionFunctions()) {
        Style::Extractor extractor(element);
        CheckedRef style = element->renderer()->style();
        if (auto computedValue = extractor.propertyValueInStyle(style, directionCSSPropertyID, CSSValuePool::singleton(), nullptr))
            cssValue = computedValue;
    }

    RefPtr gridTemplateListValue = dynamicDowncast<CSSGridTemplateListValue>(cssValue.get());
    if (!gridTemplateListValue)
        return { };

    return WTF::switchOn(gridTemplateListValue->list(),
        [&](CSS::Keyword::None) -> Vector<String> {
            return { };
        },
        [&](const CSS::GridSubgrid&) -> Vector<String> {
            return { };
        },
        [&](const CSS::GridTrackList& trackList) -> Vector<String> {
            Vector<String> trackSizes;

            for (auto& track : trackList.value) {
                WTF::switchOn(track,
                    [&](const CSS::GridLineNames&) {
                        // Only adding track sizes, so line names are ignored.
                    },
                    [&](const CSS::GridTrackSize& trackSize) {
                        trackSizes.append(CSS::serializationForCSS(CSS::defaultSerializationContext(), trackSize));
                    },
                    [&](const CSS::GridTrackRepeatFunction& repeatFunction) {
                        auto handleValueIgnoringLineNames = [&](const auto& repeatedValue) {
                            if (auto* trackSize = std::get_if<CSS::GridTrackSize>(&repeatedValue))
                                trackSizes.append(CSS::serializationForCSS(CSS::defaultSerializationContext(), *trackSize));
                        };

                        WTF::switchOn(repeatFunction->repetitions,
                            [&](const CSS::Integer<CSS::Positive, unsigned>& numberOfRepetitions) {
                                return WTF::switchOn(numberOfRepetitions,
                                    [&](const CSS::Integer<CSS::Positive, unsigned>::Raw& numberOfRepetitions) {
                                        for (unsigned i = 0; i < numberOfRepetitions.value; ++i) {
                                            for (auto& repeatedValue : repeatFunction->repeated)
                                                handleValueIgnoringLineNames(repeatedValue);
                                        }
                                    },
                                    [&](const CSS::Integer<CSS::Positive, unsigned>::Calc&) {
                                        // Number of repetitions is not yet calculated.
                                    }
                                );
                            },
                            [&](CSS::SpecificKeyword auto const& /* auto-fit or auto-fill */) {
                                while (trackSizes.size() < expectedTrackCount) {
                                    for (auto& repeatedValue : repeatFunction->repeated) {
                                        handleValueIgnoringLineNames(repeatedValue);
                                        if (trackSizes.size() >= expectedTrackCount)
                                            break;
                                    }
                                }
                            }
                        );
                    }
                );
            }

            return trackSizes;
        }
    );
}

static Style::GridOrderedNamedLinesMap gridLineNames(const Style::ComputedStyle* renderStyle, Style::GridTrackSizingDirection direction, unsigned expectedLineCount)
{
    if (!renderStyle)
        return { };
    
    Style::GridOrderedNamedLinesMap combinedGridLineNames;
    auto appendLineNames = [&](unsigned index, const Style::GridLineNames& newNames) {
        if (auto result = combinedGridLineNames.map.add(index, newNames); !result.isNewEntry)
            result.iterator->value.value.value.appendVector(newNames.value.value);
    };

    auto& tracks = renderStyle->gridTemplateList(direction);

    for (auto& [i, names] : tracks.orderedNamedLines.map)
        appendLineNames(i, names);

    auto& autoRepeatOrderedGridLineNames = tracks.autoRepeatOrderedNamedLines.map;
    auto autoRepeatInsertionPoint = tracks.autoRepeatInsertionPoint;
    unsigned autoRepeatIndex = 0;
    while (autoRepeatOrderedGridLineNames.size() && autoRepeatIndex < expectedLineCount - autoRepeatInsertionPoint) {
        auto names = autoRepeatOrderedGridLineNames.get(autoRepeatIndex % autoRepeatOrderedGridLineNames.size());
        auto lineIndex = autoRepeatIndex + autoRepeatInsertionPoint;
        appendLineNames(lineIndex, names);
        ++autoRepeatIndex;
    }

    for (auto& [name, indexes] : renderStyle->gridTemplateAreas().implicitNamedGridLines(direction).map) {
        for (auto i : indexes)
            appendLineNames(i, Style::GridLineNames { { name } });
    }
    
    return combinedGridLineNames;
}

std::optional<InspectorOverlay::Highlight::GridHighlightOverlay> InspectorOverlay::buildGridOverlay(const InspectorOverlay::Grid& gridOverlay, bool offsetBoundsByScroll, const LocalFrameView* localRootViewForMainFrameView)
{
    // If the node WeakPtr has been cleared, then the node is gone and there's nothing to draw.
    if (!gridOverlay.gridNode) {
        m_activeGridOverlays.removeAllMatching([&] (const InspectorOverlay::Grid& gridOverlay) {
            return !gridOverlay.gridNode;
        });
        return { };
    }

    // Always re-check because the node's renderer may have changed since being added.
    // If renderer is no longer a grid, then remove the grid overlay for the node.
    RefPtr node = gridOverlay.gridNode.get();
    CheckedPtr renderer = node->renderer();
    if (!is<RenderGrid>(renderer)) {
        removeGridOverlayForNode(*node);
        return { };
    }

    constexpr auto translucentLabelBackgroundColor = Color::white.colorWithAlphaByte(230);

    RefPtr geometryFrame = frameForGeometry();
    RefPtr pageView = geometryFrame ? geometryFrame->virtualView() : nullptr;
    if (!pageView)
        return { };
    FloatRect viewportBounds = { { 0, 0 }, pageView->sizeForVisibleContent() };

    auto scrollPosition = pageView->scrollPosition();
    if (offsetBoundsByScroll)
        viewportBounds.setLocation(scrollPosition);

    // The area under the window's toolbar is drawable, but not meaningfully visible, so we must account for that space.
    auto topEdgeInset = pageView->obscuredContentInsets(ScrollView::InsetType::WebCoreOrPlatformInset).top();

    // Against the page's view, as for the page highlight.
    // FIXME: <https://webkit.org/b/335688> In a transformed iframe, viewportBounds is mapped into the local root's view, but scrollPosition, topEdgeInset
    // and the label sizes are in the main frame's, so the label flips below happen at a different place than in the page
    // highlight. Do them in the main frame's view instead. Also, once no frame of this process is in view, the UI process
    // stops sending it the main frame's viewport info (shouldSendMainFrameViewportInfo()), so scrollPosition can be stale
    // and extended lines drawn across the view can lag behind a horizontal scroll.
    if (localRootViewForMainFrameView) {
        ASSERT(!offsetBoundsByScroll);
        RefPtr page { this->page() };
        RefPtr mainFrameView { page ? protect(page->mainFrame())->virtualView() : nullptr };
        if (!mainFrameView)
            return { };

        viewportBounds = localRootViewForMainFrameView->convertFromRootViewAcrossIsolatedFrames(FloatRect { { }, FloatSize { mainFrameView->layoutViewportRectIncludingObscuredInsets().size() } });
        scrollPosition = mainFrameView->scrollPosition();
        topEdgeInset = page->obscuredContentInsets().top();
    }

    CheckedRef renderGrid = downcast<RenderGrid>(*renderer);
    auto columnPositions = renderGrid->columnPositions();
    auto rowPositions = renderGrid->rowPositions();
    if (!columnPositions.size() || !rowPositions.size())
        return { };

    LayoutUnit gridLanesContentSize = renderGrid->gridLanesContentSizeForWebInspectorOverlay();

    // There are no actual rows or columns in the stacking axis of a grid lanes layout.
    // But we can borrow the concept to draw the two lines at the start and end of the stacking axis.
    if (renderGrid->hasStackingAxisRows()) {
        auto firstRowPosition = rowPositions[0];
        auto lastRowPosition = rowPositions[0] + gridLanesContentSize;
        rowPositions = Vector<LayoutUnit> { firstRowPosition, lastRowPosition };
    }

    if (renderGrid->hasStackingAxisColumns()) {
        auto firstColumnPosition = columnPositions[0];
        auto lastColumnPosition = columnPositions[0] + gridLanesContentSize;
        columnPositions = Vector<LayoutUnit> { firstColumnPosition, lastColumnPosition };
    }

    float gridStartX = columnPositions[0];
    float gridEndX = columnPositions[columnPositions.size() - 1];
    float gridStartY = rowPositions[0];
    float gridEndY = rowPositions[rowPositions.size() - 1];

    RefPtr containingFrame = protect(node->document())->frame();
    if (!containingFrame)
        return { };
    RefPtr containingView = containingFrame->view();
    if (!containingView)
        return { };

    CheckedPtr computedStyle = node->computedStyle();
    if (!computedStyle)
        return { };

    auto isHorizontalWritingMode = computedStyle->writingMode().isHorizontal();
    auto isDirectionFlipped = computedStyle->writingMode().isBidiRTL();
    auto isWritingModeFlipped = computedStyle->writingMode().isBlockFlipped();
    auto contentBox = renderGrid->absoluteBoundingBoxRectIgnoringTransforms();

    auto columnLineAt = [&](float x) -> FloatLine {
        FloatPoint startPoint;
        FloatPoint endPoint;
        if (isHorizontalWritingMode) {
            startPoint = { isDirectionFlipped ? contentBox.width() - x : x, isWritingModeFlipped ? contentBox.height() - gridStartY : gridStartY };
            endPoint = { isDirectionFlipped ? contentBox.width() - x : x, isWritingModeFlipped ? contentBox.height() - gridEndY : gridEndY };
        } else {
            startPoint = { isWritingModeFlipped ? contentBox.width() - gridStartY : gridStartY, isDirectionFlipped ? contentBox.height() - x : x };
            endPoint = { isWritingModeFlipped ? contentBox.width() - gridEndY : gridEndY, isDirectionFlipped ? contentBox.height() - x : x };
        }
        return {
            containingView->contentsToRootView(renderGrid->localToContainerPoint(startPoint, nullptr)),
            containingView->contentsToRootView(renderGrid->localToContainerPoint(endPoint, nullptr)),
        };
    };
    auto rowLineAt = [&](float y) -> FloatLine {
        FloatPoint startPoint;
        FloatPoint endPoint;
        if (isHorizontalWritingMode) {
            startPoint = { isDirectionFlipped ? contentBox.width() - gridStartX : gridStartX, isWritingModeFlipped ? contentBox.height() - y : y };
            endPoint = { isDirectionFlipped ? contentBox.width() - gridEndX : gridEndX, isWritingModeFlipped ? contentBox.height() - y : y };
        } else {
            startPoint = { isWritingModeFlipped ? contentBox.width() - y : y, isDirectionFlipped ? contentBox.height() - gridStartX : gridStartX };
            endPoint = { isWritingModeFlipped ? contentBox.width() - y : y, isDirectionFlipped ? contentBox.height() - gridEndX : gridEndX };
        }
        return {
            containingView->contentsToRootView(renderGrid->localToContainerPoint(startPoint, nullptr)),
            containingView->contentsToRootView(renderGrid->localToContainerPoint(endPoint, nullptr)),
        };
    };

    auto correctedArrowDirection = [&](InspectorOverlayLabel::Arrow::Direction direction, Style::GridTrackSizingDirection sizingDirection) -> InspectorOverlayLabel::Arrow::Direction {
        if ((sizingDirection == Style::GridTrackSizingDirection::Columns && isWritingModeFlipped) || (sizingDirection == Style::GridTrackSizingDirection::Rows && isDirectionFlipped)) {
            switch (direction) {
            case InspectorOverlayLabel::Arrow::Direction::Down:
                direction = InspectorOverlayLabel::Arrow::Direction::Up;
                break;
            case InspectorOverlayLabel::Arrow::Direction::Up:
                direction = InspectorOverlayLabel::Arrow::Direction::Down;
                break;
            case InspectorOverlayLabel::Arrow::Direction::Left:
                direction = InspectorOverlayLabel::Arrow::Direction::Right;
                break;
            case InspectorOverlayLabel::Arrow::Direction::Right:
                direction = InspectorOverlayLabel::Arrow::Direction::Left;
                break;
            case InspectorOverlayLabel::Arrow::Direction::None:
                break;
            }
        }

        if (!isHorizontalWritingMode) {
            switch (direction) {
            case InspectorOverlayLabel::Arrow::Direction::Down:
                direction = InspectorOverlayLabel::Arrow::Direction::Right;
                break;
            case InspectorOverlayLabel::Arrow::Direction::Up:
                direction = InspectorOverlayLabel::Arrow::Direction::Left;
                break;
            case InspectorOverlayLabel::Arrow::Direction::Left:
                direction = InspectorOverlayLabel::Arrow::Direction::Up;
                break;
            case InspectorOverlayLabel::Arrow::Direction::Right:
                direction = InspectorOverlayLabel::Arrow::Direction::Down;
                break;
            case InspectorOverlayLabel::Arrow::Direction::None:
                break;
            }
        }

        return direction;
    };

    auto correctedArrowAlignment = [&](InspectorOverlayLabel::Arrow::Alignment alignment, Style::GridTrackSizingDirection sizingDirection) -> InspectorOverlayLabel::Arrow::Alignment {
        if ((sizingDirection == Style::GridTrackSizingDirection::Rows && isWritingModeFlipped) || (sizingDirection == Style::GridTrackSizingDirection::Columns && isDirectionFlipped)) {
            if (alignment == InspectorOverlayLabel::Arrow::Alignment::Leading)
                return InspectorOverlayLabel::Arrow::Alignment::Trailing;
            if (alignment == InspectorOverlayLabel::Arrow::Alignment::Trailing)
                return InspectorOverlayLabel::Arrow::Alignment::Leading;
        }

        return alignment;
    };

    InspectorOverlay::Highlight::GridHighlightOverlay gridHighlightOverlay;
    gridHighlightOverlay.color = gridOverlay.config.gridColor;

    // Draw columns and rows.
    auto& columnWidths = renderGrid->trackSizesForComputedStyle(Style::GridTrackSizingDirection::Columns);
    auto columnLineNames = gridLineNames(protect(node->renderStyle()), Style::GridTrackSizingDirection::Columns, columnPositions.size());
    auto authoredTrackColumnSizes = authoredGridTrackSizes(node, Style::GridTrackSizingDirection::Columns, columnWidths.size());
    FloatLine previousColumnEndLine;
    for (unsigned i = 0; i < columnPositions.size(); ++i) {
        auto columnStartLine = columnLineAt(columnPositions[i]);

        if (gridOverlay.config.showExtendedGridLines) {
            auto extendedLine = columnStartLine.extendedToBounds(viewportBounds);
            gridHighlightOverlay.gridLines.append(extendedLine);
        } else {
            gridHighlightOverlay.gridLines.append(columnStartLine);
        }

        // Draw only the bounding lines of the stacking axis.
        if (renderGrid->hasStackingAxisColumns())
            continue;
        
        FloatLine gapLabelLine = columnStartLine;
        if (i) {
            gridHighlightOverlay.gaps.append({ previousColumnEndLine.start(), columnStartLine.start(), columnStartLine.end(), previousColumnEndLine.end() });
            FloatLine lineBetweenColumnTops = { columnStartLine.start(), previousColumnEndLine.start() };
            FloatLine lineBetweenColumnBottoms = { columnStartLine.end(), previousColumnEndLine.end() };
            gapLabelLine = { lineBetweenColumnTops.pointAtRelativeDistance(0.5), lineBetweenColumnBottoms.pointAtRelativeDistance(0.5) };
        }

        if (i < columnWidths.size() && i < columnPositions.size()) {
            auto width = columnWidths[i];
            auto columnEndLine = columnLineAt(columnPositions[i] + width);

            if (gridOverlay.config.showExtendedGridLines) {
                auto extendedLine = columnEndLine.extendedToBounds(viewportBounds);
                gridHighlightOverlay.gridLines.append(extendedLine);
            } else {
                gridHighlightOverlay.gridLines.append(columnEndLine);
            }
            previousColumnEndLine = columnEndLine;
            
            if (gridOverlay.config.showTrackSizes) {
                auto authoredTrackSize = i < authoredTrackColumnSizes.size() ? authoredTrackColumnSizes[i] : "auto"_s;
                FloatLine trackTopLine = { columnStartLine.start(), columnEndLine.start() };
                gridHighlightOverlay.labels.append({ authoredTrackSize, trackTopLine.pointAtRelativeDistance(0.5), translucentLabelBackgroundColor, { correctedArrowDirection(InspectorOverlayLabel::Arrow::Direction::Up, Style::GridTrackSizingDirection::Columns), InspectorOverlayLabel::Arrow::Alignment::Middle } });
            }
        } else
            previousColumnEndLine = columnStartLine;

        StringBuilder lineLabel;
        if (gridOverlay.config.showLineNumbers) {
            lineLabel.append(i + 1);
            if (i <= authoredTrackColumnSizes.size())
                lineLabel.append(emSpace, -static_cast<int>(authoredTrackColumnSizes.size() - i + 1));
        }
        if (gridOverlay.config.showLineNames) {
            for (auto lineName : columnLineNames.map.get(i)) {
                if (!lineLabel.isEmpty())
                    lineLabel.append(thinSpace, bullet, thinSpace);
                lineLabel.append(lineName.value);
            }
        }

        if (!lineLabel.isEmpty()) {
            auto text = lineLabel.toString();
            auto arrowDirection = correctedArrowDirection(InspectorOverlayLabel::Arrow::Direction::Down, Style::GridTrackSizingDirection::Columns);
            auto arrowAlignment = correctedArrowAlignment(InspectorOverlayLabel::Arrow::Alignment::Middle, Style::GridTrackSizingDirection::Columns);

            if (!i)
                arrowAlignment = correctedArrowAlignment(InspectorOverlayLabel::Arrow::Alignment::Leading, Style::GridTrackSizingDirection::Columns);
            else if (i == columnPositions.size() - 1)
                arrowAlignment = correctedArrowAlignment(InspectorOverlayLabel::Arrow::Alignment::Trailing, Style::GridTrackSizingDirection::Columns);

            auto expectedLabelSize = InspectorOverlayLabel::expectedSize(text, arrowDirection);
            auto gapLabelPosition = gapLabelLine.start();

            if (gapLabelLine.start().y() - expectedLabelSize.height() - topEdgeInset + scrollPosition.y() - viewportBounds.y() < 0) {
                arrowDirection = correctedArrowDirection(InspectorOverlayLabel::Arrow::Direction::Up, Style::GridTrackSizingDirection::Columns);

                // Special case for the first column to make sure the label will be out of the way of the first row's label.
                // The label heights will be the same, as they use the same font, so moving down by this label's size will
                // create enough space for this special circumstance.
                if (!i)
                    gapLabelPosition = gapLabelLine.pointAtAbsoluteDistance(expectedLabelSize.height());
            }

            gridHighlightOverlay.labels.append({ text, gapLabelPosition, translucentLabelBackgroundColor, { arrowDirection, arrowAlignment } });
        }
    }

    auto& rowHeights = renderGrid->trackSizesForComputedStyle(Style::GridTrackSizingDirection::Rows);
    auto rowLineNames = gridLineNames(protect(node->renderStyle()), Style::GridTrackSizingDirection::Rows, rowPositions.size());
    auto authoredTrackRowSizes = authoredGridTrackSizes(node, Style::GridTrackSizingDirection::Rows, rowHeights.size());
    FloatLine previousRowEndLine;
    for (unsigned i = 0; i < rowPositions.size(); ++i) {
        auto rowStartLine = rowLineAt(rowPositions[i]);

        if (gridOverlay.config.showExtendedGridLines) {
            auto extendedLine = rowStartLine.extendedToBounds(viewportBounds);
            gridHighlightOverlay.gridLines.append(extendedLine);
        } else {
            gridHighlightOverlay.gridLines.append(rowStartLine);
        }

        // Draw only the bounding lines of the stacking axis.
        if (renderGrid->hasStackingAxisRows())
            continue;

        FloatPoint gapLabelPosition = rowStartLine.start();
        if (i) {
            FloatLine lineBetweenRowStarts = { rowStartLine.start(), previousRowEndLine.start() };
            gridHighlightOverlay.gaps.append({ previousRowEndLine.start(), previousRowEndLine.end(), rowStartLine.end(), rowStartLine.start() });
            gapLabelPosition = lineBetweenRowStarts.pointAtRelativeDistance(0.5);
        }

        if (i < rowHeights.size() && i < rowPositions.size()) {
            auto height = rowHeights[i];
            auto rowEndLine = rowLineAt(rowPositions[i] + height);

            if (gridOverlay.config.showExtendedGridLines) {
                auto extendedLine = rowEndLine.extendedToBounds(viewportBounds);
                gridHighlightOverlay.gridLines.append(extendedLine);
            } else {
                gridHighlightOverlay.gridLines.append(rowEndLine);
            }
            previousRowEndLine = rowEndLine;

            if (gridOverlay.config.showTrackSizes) {
                auto authoredTrackSize = i < authoredTrackRowSizes.size() ? authoredTrackRowSizes[i] : "auto"_s;
                FloatLine trackLeftLine = { rowStartLine.start(), rowEndLine.start() };
                gridHighlightOverlay.labels.append({ authoredTrackSize, trackLeftLine.pointAtRelativeDistance(0.5), translucentLabelBackgroundColor, { correctedArrowDirection(InspectorOverlayLabel::Arrow::Direction::Left, Style::GridTrackSizingDirection::Rows), InspectorOverlayLabel::Arrow::Alignment::Middle } });
            }
        } else
            previousRowEndLine = rowStartLine;

        StringBuilder lineLabel;
        if (gridOverlay.config.showLineNumbers) {
            lineLabel.append(i + 1);
            if (i <= authoredTrackRowSizes.size())
                lineLabel.append(emSpace, -static_cast<int>(authoredTrackRowSizes.size() - i + 1));
        }
        if (gridOverlay.config.showLineNames) {
            for (auto lineName : rowLineNames.map.get(i)) {
                if (!lineLabel.isEmpty())
                    lineLabel.append(thinSpace, bullet, thinSpace);
                lineLabel.append(lineName.value);
            }
        }

        if (!lineLabel.isEmpty()) {
            auto text = lineLabel.toString();
            auto arrowDirection = correctedArrowDirection(InspectorOverlayLabel::Arrow::Direction::Right, Style::GridTrackSizingDirection::Rows);
            auto arrowAlignment = correctedArrowAlignment(InspectorOverlayLabel::Arrow::Alignment::Middle, Style::GridTrackSizingDirection::Rows);

            if (!i)
                arrowAlignment = correctedArrowAlignment(InspectorOverlayLabel::Arrow::Alignment::Leading, Style::GridTrackSizingDirection::Rows);
            else if (i == rowPositions.size() - 1)
                arrowAlignment = correctedArrowAlignment(InspectorOverlayLabel::Arrow::Alignment::Trailing, Style::GridTrackSizingDirection::Rows);

            auto expectedLabelSize = InspectorOverlayLabel::expectedSize(text, arrowDirection);
            if (gapLabelPosition.x() - expectedLabelSize.width() + scrollPosition.x() - viewportBounds.x() < 0)
                arrowDirection = correctedArrowDirection(InspectorOverlayLabel::Arrow::Direction::Left, Style::GridTrackSizingDirection::Rows);

            gridHighlightOverlay.labels.append({ text, gapLabelPosition, translucentLabelBackgroundColor, { arrowDirection, arrowAlignment } });
        }
    }

    if (gridOverlay.config.showAreaNames && !renderGrid->isGridLanes()) {
        for (auto& [name, area] : node->renderStyle()->gridTemplateAreas().map.map) {
            // Named grid areas will always be rectangular per the CSS Grid specification.
            auto columnStartLine = columnLineAt(columnPositions[area.columns.startLine()]);
            auto columnEndLine = columnLineAt(columnPositions[area.columns.endLine() - 1] + columnWidths[area.columns.endLine() - 1]);
            auto rowStartLine = rowLineAt(rowPositions[area.rows.startLine()]);
            auto rowEndLine = rowLineAt(rowPositions[area.rows.endLine() - 1] + rowHeights[area.rows.endLine() - 1]);

            std::optional<FloatPoint> topLeft = columnStartLine.intersectionWith(rowStartLine);
            std::optional<FloatPoint> topRight = columnEndLine.intersectionWith(rowStartLine);
            std::optional<FloatPoint> bottomRight = columnEndLine.intersectionWith(rowEndLine);
            std::optional<FloatPoint> bottomLeft = columnStartLine.intersectionWith(rowEndLine);

            // If any two lines are coincident with each other, they will not have an intersection, which can occur with extreme `transform: perspective(...)` values.
            if (!topLeft || !topRight || !bottomRight || !bottomLeft)
                continue;

            InspectorOverlay::Highlight::GridHighlightOverlay::Area highlightOverlayArea;
            highlightOverlayArea.name = name;
            highlightOverlayArea.quad = { *topLeft, *topRight, *bottomRight, *bottomLeft };
            gridHighlightOverlay.areas.append(highlightOverlayArea);
        }
    }

    // For grid lanes layouts, draw gaps between items in the stacking axis direction.
    if (renderGrid->isGridLanes()) {
        auto& orderIterator = renderGrid->currentGrid().orderIterator();

        struct ItemInfo {
            CheckedPtr<RenderBox> item;
            FloatRect bounds;
            unsigned trackStart;
            unsigned trackEnd;
        };

        Vector<ItemInfo> allItems;
        for (CheckedRef gridItem : orderIterator.gridItems()) {
            auto gridArea = renderGrid->currentGrid().gridItemArea(gridItem);
            auto absoluteRect = FloatRect { gridItem->absoluteBoundingBoxRect(true) };
            absoluteRect.expand(gridItem->marginBox());

            auto minCorner = containingView->contentsToRootView(absoluteRect.minXMinYCorner());
            auto maxCorner = containingView->contentsToRootView(absoluteRect.maxXMaxYCorner());
            FloatRect rootRect { minCorner, maxCorner - minCorner };

            if (renderGrid->hasStackingAxisRows()) {
                auto& columnSpan = gridArea.columns;
                if (!columnSpan.isTranslatedDefinite())
                    continue;
                allItems.append({ gridItem.ptr(), rootRect, columnSpan.startLine(), columnSpan.endLine() });
            } else {
                auto& rowSpan = gridArea.rows;
                if (!rowSpan.isTranslatedDefinite())
                    continue;
                allItems.append({ gridItem.ptr(), rootRect, rowSpan.startLine(), rowSpan.endLine() });
            }
        }

        unsigned gridAxisTrackCount = renderGrid->hasStackingAxisRows() ? columnWidths.size() : rowHeights.size();

        for (unsigned trackIndex = 0; trackIndex < gridAxisTrackCount; ++trackIndex) {
            Vector<ItemInfo*> itemsInTrack;
            for (auto& itemInfo : borrow(allItems)) {
                if (trackIndex >= itemInfo.trackStart && trackIndex < itemInfo.trackEnd)
                    itemsInTrack.append(&itemInfo);
            }

            if (itemsInTrack.size() < 2)
                continue;

            if (renderGrid->hasStackingAxisRows()) {
                std::ranges::sort(borrow(itemsInTrack).get(), [](ItemInfo* a, ItemInfo* b) {
                    return a->bounds.y() < b->bounds.y();
                });
            } else {
                std::ranges::sort(borrow(itemsInTrack).get(), [](ItemInfo* a, ItemInfo* b) {
                    return a->bounds.x() < b->bounds.x();
                });
            }

            for (size_t i = 1; i < itemsInTrack.size(); ++i) {
                auto& previousItem = *copy(itemsInTrack[i - 1]);
                auto& currentItem = *copy(itemsInTrack[i]);

                FloatQuad gapQuad;
                if (renderGrid->hasStackingAxisRows()) {
                    float gapTop = previousItem.bounds.maxY();
                    float gapBottom = currentItem.bounds.y();
                    if (gapBottom <= gapTop)
                        continue;

                    float gapLeft = std::max(previousItem.bounds.x(), currentItem.bounds.x());
                    float gapRight = std::min(previousItem.bounds.maxX(), currentItem.bounds.maxX());
                    if (gapRight <= gapLeft)
                        continue;

                    gapQuad = {
                        { gapLeft, gapTop },
                        { gapRight, gapTop },
                        { gapRight, gapBottom },
                        { gapLeft, gapBottom },
                    };
                } else {
                    float gapLeft = previousItem.bounds.maxX();
                    float gapRight = currentItem.bounds.x();
                    if (gapRight <= gapLeft)
                        continue;

                    float gapTop = std::max(previousItem.bounds.y(), currentItem.bounds.y());
                    float gapBottom = std::min(previousItem.bounds.maxY(), currentItem.bounds.maxY());
                    if (gapBottom <= gapTop)
                        continue;

                    gapQuad = {
                        { gapLeft, gapTop },
                        { gapRight, gapTop },
                        { gapRight, gapBottom },
                        { gapLeft, gapBottom },
                    };
                }

                gridHighlightOverlay.gaps.append(gapQuad);
            }
        }
    }

    if (gridOverlay.config.showOrderNumbers) {
        Vector<CheckedPtr<RenderBox>> gridItemsInDOMOrder;
        bool hasCustomOrder = false;

        auto& orderIterator = renderGrid->currentGrid().orderIterator();
        HashSet<SingleThreadWeakRef<const RenderBox>> gridItemSet;
        for (CheckedRef gridItem : orderIterator.gridItems())
            gridItemSet.add(gridItem.get());

        for (RefPtr child = node->firstChild(); child; child = child->nextSibling()) {
            if (CheckedPtr renderer = dynamicDowncast<RenderBox>(child->renderer())) {
                if (!gridItemSet.contains(*renderer))
                    continue;

                gridItemsInDOMOrder.append(renderer);

                if (!renderer->style().order().isZero())
                    hasCustomOrder = true;
            }
        }

        for (CheckedRef gridItem : orderIterator.gridItems()) {
            FloatQuad itemBounds;

            if (renderGrid->isGridLanes()) {
                // For grid lanes layouts, use absoluteBoundingBoxRect to get the visual position
                // accounting for all scroll offsets and transforms including zoom.
                auto absoluteRect = FloatRect { gridItem->absoluteBoundingBoxRect(true) };
                auto margins = gridItem->marginBox();
                absoluteRect.expand(FloatBoxExtent { margins.top(), margins.right(), margins.bottom(), margins.left() });
                itemBounds = FloatQuad {
                    containingView->contentsToRootView(absoluteRect.minXMinYCorner()),
                    containingView->contentsToRootView(absoluteRect.maxXMinYCorner()),
                    containingView->contentsToRootView(absoluteRect.maxXMaxYCorner()),
                    containingView->contentsToRootView(absoluteRect.minXMaxYCorner())
                };
            } else {
                // For regular grid layouts, compute bounds from the grid area.
                auto gridArea = renderGrid->currentGrid().gridItemArea(gridItem);
                if (!gridArea.rows.isTranslatedDefinite() || !gridArea.columns.isTranslatedDefinite())
                    continue;

                auto columnStartIndex = gridArea.columns.startLine();
                auto columnEndIndex = gridArea.columns.endLine() - 1;
                auto rowStartIndex = gridArea.rows.startLine();
                auto rowEndIndex = gridArea.rows.endLine() - 1;

                if (columnStartIndex >= columnPositions.size() || columnEndIndex >= columnWidths.size())
                    continue;
                if (rowStartIndex >= rowPositions.size() || rowEndIndex >= rowHeights.size())
                    continue;

                auto columnStartLine = columnLineAt(columnPositions[columnStartIndex]);
                auto columnEndLine = columnLineAt(columnPositions[columnEndIndex] + columnWidths[columnEndIndex]);
                auto rowStartLine = rowLineAt(rowPositions[rowStartIndex]);
                auto rowEndLine = rowLineAt(rowPositions[rowEndIndex] + rowHeights[rowEndIndex]);

                std::optional<FloatPoint> topLeft = columnStartLine.intersectionWith(rowStartLine);
                std::optional<FloatPoint> topRight = columnEndLine.intersectionWith(rowStartLine);
                std::optional<FloatPoint> bottomRight = columnEndLine.intersectionWith(rowEndLine);
                std::optional<FloatPoint> bottomLeft = columnStartLine.intersectionWith(rowEndLine);

                if (!topLeft || !topRight || !bottomRight || !bottomLeft)
                    continue;

                itemBounds = { *topLeft, *topRight, *bottomRight, *bottomLeft };
            }

            StringBuilder orderNumbers;

            if (auto index = gridItemsInDOMOrder.find(gridItem.ptr()); index != notFound)
                orderNumbers.append(WEB_UI_FORMAT_STRING("Item %lu", "Inspector Grid Item DOM order label", static_cast<unsigned long>(index + 1)));

            if (auto order = gridItem->style().order(); !order.isZero() || hasCustomOrder)
                orderNumbers.append(orderNumbers.isEmpty() ? ""_s : "\n"_s, WEB_UI_FORMAT_STRING("order: %d", "Inspector Grid Item CSS order property label", order.value));

            if (!orderNumbers.isEmpty())
                gridHighlightOverlay.labels.append({ orderNumbers.toString(), itemBounds.center(), Color::white.colorWithAlphaByte(230), { InspectorOverlayLabel::Arrow::Direction::None, InspectorOverlayLabel::Arrow::Alignment::None } });
        }
    }

    return { gridHighlightOverlay };
}

void InspectorOverlay::drawFlexOverlay(GraphicsContext& context, const InspectorOverlay::Highlight::FlexHighlightOverlay& flexHighlightOverlay)
{
    GraphicsContextStateSaver saver(context);
    context.setStrokeThickness(1);
    context.setStrokeColor(flexHighlightOverlay.color);
    context.strokePath(quadToPath(flexHighlightOverlay.containerBounds));

    for (const auto& bounds : borrow(flexHighlightOverlay.itemBounds))
        context.strokePath(quadToPath(bounds));

    for (const auto& mainAxisGap : borrow(flexHighlightOverlay.mainAxisGaps)) {
        context.strokePath(quadToPath(mainAxisGap));
        drawLayoutHatching(context, mainAxisGap);
    }

    {
        GraphicsContextStateSaver mainAxisSpaceContextSaver(context);
        context.setAlpha(0.5);

        constexpr auto mainAxisSpaceDensity = 3;
        for (auto mainAxisSpaceBetweenItemAndGap : flexHighlightOverlay.mainAxisSpaceBetweenItemsAndGaps)
            drawLayoutStippling(context, mainAxisSpaceBetweenItemAndGap, mainAxisSpaceDensity);
    }

    for (const auto& crossAxisGap : borrow(flexHighlightOverlay.crossAxisGaps)) {
        context.strokePath(quadToPath(crossAxisGap));
        drawLayoutHatching(context, crossAxisGap, Flip::Yes);
    }

    context.setAlpha(0.7);
    constexpr auto spaceBetweenItemsAndCrossAxisSpaceStipplingDensity = 6;
    for (const auto& crossAxisSpaceBetweenItemAndGap : borrow(flexHighlightOverlay.spaceBetweenItemsAndCrossAxisSpace))
        drawLayoutStippling(context, crossAxisSpaceBetweenItemAndGap, spaceBetweenItemsAndCrossAxisSpaceStipplingDensity);

    for (auto label : flexHighlightOverlay.labels)
        label.draw(context);
}

std::optional<InspectorOverlay::Highlight::FlexHighlightOverlay> InspectorOverlay::buildFlexOverlay(const InspectorOverlay::Flex& flexOverlay)
{
    // If the node WeakPtr has been cleared, then the node is gone and there's nothing to draw.
    if (!flexOverlay.flexNode) {
        m_activeFlexOverlays.removeAllMatching([&] (const InspectorOverlay::Flex& flexOverlay) {
            return !flexOverlay.flexNode;
        });
        return { };
    }

    // Always re-check because the node's renderer may have changed since being added.
    // If renderer is no longer a flex, then remove the flex overlay for the node.
    RefPtr node = flexOverlay.flexNode.get();
    CheckedPtr renderer = node->renderer();
    if (!is<RenderFlexibleBox>(renderer)) {
        removeFlexOverlayForNode(*node);
        return { };
    }

    CheckedRef renderFlex = downcast<RenderFlexibleBox>(*renderer);

    auto itemsAtStartOfLine = m_owner->overlayOwnerFlexLineStarts(renderFlex);

    RefPtr containingFrame = protect(node->document())->frame();
    if (!containingFrame)
        return { };
    RefPtr containingView = containingFrame->view();
    if (!containingView)
        return { };

    CheckedPtr computedStyle = node->computedStyle();
    if (!computedStyle)
        return { };

    auto wasRowDirection = !computedStyle->isColumnFlexDirection();
    auto isBlockFlipped = computedStyle->writingMode().isBlockFlipped();
    auto isRightToLeftDirection = computedStyle->writingMode().isBidiRTL();

    auto isRowDirection = wasRowDirection ^ !computedStyle->writingMode().isHorizontal();
    auto isMainAxisDirectionReversed = computedStyle->isReverseFlexDirection() ^ (wasRowDirection ? isRightToLeftDirection : isBlockFlipped);
    auto isCrossAxisDirectionReversed = computedStyle->flexWrap().isReverse() ^ (wasRowDirection ? isBlockFlipped : isRightToLeftDirection);

    auto localQuadToRootQuad = [&](const FloatQuad& quad) {
        return FloatQuad(
            containingView->contentsToRootView(quad.p1()),
            containingView->contentsToRootView(quad.p2()),
            containingView->contentsToRootView(quad.p3()),
            containingView->contentsToRootView(quad.p4())
        );
    };

    auto childQuadToRootQuad = [&](const FloatQuad& quad) {
        return FloatQuad(
            containingView->contentsToRootView(renderFlex->localToContainerPoint(quad.p1(), nullptr)),
            containingView->contentsToRootView(renderFlex->localToContainerPoint(quad.p2(), nullptr)),
            containingView->contentsToRootView(renderFlex->localToContainerPoint(quad.p3(), nullptr)),
            containingView->contentsToRootView(renderFlex->localToContainerPoint(quad.p4(), nullptr))
        );
    };

    auto correctedMainAxisLeadingEdge = [&](const LayoutRect& rect) {
        if (isRowDirection)
            return isMainAxisDirectionReversed ? rect.maxX() : rect.x();
        return isMainAxisDirectionReversed ? rect.maxY() : rect.y();
    };

    auto correctedMainAxisTrailingEdge = [&](const LayoutRect& rect) {
        if (isRowDirection)
            return isMainAxisDirectionReversed ? rect.x() : rect.maxX();
        return isMainAxisDirectionReversed ? rect.y() : rect.maxY();
    };

    auto correctedCrossAxisLeadingEdge = [&](const LayoutRect& rect) {
        if (isRowDirection)
            return isCrossAxisDirectionReversed ? rect.maxY() : rect.y();
        return isCrossAxisDirectionReversed ? rect.maxX() : rect.x();
    };

    auto correctedCrossAxisTrailingEdge = [&](const LayoutRect& rect) {
        if (isRowDirection)
            return isCrossAxisDirectionReversed ? rect.y() : rect.maxY();
        return isCrossAxisDirectionReversed ? rect.x() : rect.maxX();
    };

    auto correctedCrossAxisMin = [&](float a, float b) {
        return isCrossAxisDirectionReversed ? std::fmax(a, b) : std::fmin(a, b);
    };

    auto correctedCrossAxisMax = [&](float a, float b) {
        return isCrossAxisDirectionReversed ? std::fmin(a, b) : std::fmax(a, b);
    };

    auto correctedPoint = [&](float mainAxisLocation, float crossAxisLocation) {
        return isRowDirection ? FloatPoint(mainAxisLocation, crossAxisLocation) : FloatPoint(crossAxisLocation, mainAxisLocation);
    };

    auto populateHighlightForGapOrSpace = [&](float fromMainAxisEdge, float toMainAxisEdge, float fromCrossAxisEdge, float toCrossAxisEdge, Vector<FloatQuad>& gapsSet) {
        gapsSet.append(childQuadToRootQuad({
            correctedPoint(fromMainAxisEdge, fromCrossAxisEdge),
            correctedPoint(toMainAxisEdge, fromCrossAxisEdge),
            correctedPoint(toMainAxisEdge, toCrossAxisEdge),
            correctedPoint(fromMainAxisEdge, toCrossAxisEdge),
        }));
    };

    InspectorOverlay::Highlight::FlexHighlightOverlay flexHighlightOverlay;
    flexHighlightOverlay.color = flexOverlay.config.flexColor;
    flexHighlightOverlay.containerBounds = localQuadToRootQuad(renderFlex->absoluteContentQuad());

    float computedMainAxisGap = renderFlex->computeGap(RenderFlexibleBox::GapType::BetweenItems).toFloat();
    float computedCrossAxisGap = renderFlex->computeGap(RenderFlexibleBox::GapType::BetweenLines).toFloat();

    // For reasoning about the edges of the flex container, use the untransformed content rect moved to the origin of the
    // inner top-left corner of padding, which is the same relative coordinate space that each item's `frameRect()` will be in.
    auto containerRect = renderFlex->absoluteContentBox();
    containerRect.setLocation({ renderFlex->paddingLeft() + renderFlex->borderLeft(), renderFlex->paddingTop() + renderFlex->borderTop() });

    float containerMainAxisLeadingEdge = correctedMainAxisLeadingEdge(containerRect);
    float containerMainAxisTrailingEdge = correctedMainAxisTrailingEdge(containerRect);

    Vector<LayoutRect> currentLineChildrenRects;
    float currentLineCrossAxisLeadingEdge = isCrossAxisDirectionReversed ? 0.0f : std::numeric_limits<float>::max();
    float currentLineCrossAxisTrailingEdge = isCrossAxisDirectionReversed ? std::numeric_limits<float>::max() : 0.0f;
    float previousLineCrossAxisTrailingEdge = correctedCrossAxisLeadingEdge(containerRect);

    Vector<CheckedPtr<RenderBox>> renderChildrenInFlexOrder;
    Vector<CheckedPtr<RenderBox>> renderChildrenInDOMOrder;
    bool hasCustomOrder = false;

    // The container's in-flow children in order-modified document order, which is the order the flex algorithm laid
    // them out in and so the order the cached line-start indices below are relative to. A stable sort by the used
    // 'order' value keeps document order among equal values.
    for (CheckedRef flexItem : childrenOfType<RenderBox>(renderFlex.get())) {
        if (!flexItem->isOutOfFlowPositioned() && !flexItem->isExcludedFromNormalLayout())
            renderChildrenInFlexOrder.append(flexItem.ptr());
    }
    std::ranges::stable_sort(borrow(renderChildrenInFlexOrder).get(), [](auto& a, auto& b) {
        return a->style().order().value < b->style().order().value;
    });

    if (flexOverlay.config.showOrderNumbers) {
        for (RefPtr child = node->firstChild(); child; child = child->nextSibling()) {
            if (CheckedPtr renderer = dynamicDowncast<RenderBox>(child->renderer())) {
                if (!renderChildrenInFlexOrder.contains(renderer))
                    continue;

                renderChildrenInDOMOrder.append(renderer);

                if (!renderer->style().order().isZero())
                    hasCustomOrder = true;
            }
        }
    }

    size_t currentChildIndex = 0;
    for (CheckedPtr renderChild : renderChildrenInFlexOrder) {
        // Build bounds for each child and collect children on the same logical line.
        {
            auto childRect = renderChild->borderBoxRectInContainer();
            renderFlex->blockStartRelativeToPhysical(childRect);
            childRect.expand(renderChild->marginBox());

            auto itemBounds = childQuadToRootQuad({ childRect });
            flexHighlightOverlay.itemBounds.append(itemBounds);

            if (flexOverlay.config.showOrderNumbers) {
                StringBuilder orderNumbers;

                if (auto index = renderChildrenInDOMOrder.find(renderChild); index != notFound)
                    orderNumbers.append(WEB_UI_FORMAT_STRING("Item %lu", "Inspector Flex Item DOM order label", static_cast<unsigned long>(index + 1)));

                if (auto order = renderChild->style().order(); !order.isZero() || hasCustomOrder)
                    orderNumbers.append(orderNumbers.isEmpty() ? ""_s : "\n"_s, WEB_UI_FORMAT_STRING("order: %d", "Inspector Flex Item CSS order property label", order.value));

                if (!orderNumbers.isEmpty())
                    flexHighlightOverlay.labels.append({ orderNumbers.toString(), itemBounds.center(), Color::white.colorWithAlphaByte(230), { InspectorOverlayLabel::Arrow::Direction::None, InspectorOverlayLabel::Arrow::Alignment::None } });
            }

            currentLineCrossAxisLeadingEdge = correctedCrossAxisMin(currentLineCrossAxisLeadingEdge, correctedCrossAxisLeadingEdge(childRect));
            currentLineCrossAxisTrailingEdge = correctedCrossAxisMax(currentLineCrossAxisTrailingEdge, correctedCrossAxisTrailingEdge(childRect));

            currentLineChildrenRects.append(WTF::move(childRect));
            ++currentChildIndex;
        }

        // The remaining work can only be done once we have collected all of the children on the current line.
        if (!itemsAtStartOfLine.contains(currentChildIndex))
            continue;

        float previousChildMainAxisTrailingEdge = correctedMainAxisLeadingEdge(containerRect);
        for (const auto& childRect : borrow(currentLineChildrenRects)) {
            auto childMainAxisLeadingEdge = correctedMainAxisLeadingEdge(childRect);
            auto childMainAxisTrailingEdge = correctedMainAxisTrailingEdge(childRect);
            auto childCrossAxisLeadingEdge = correctedCrossAxisLeadingEdge(childRect);
            auto childCrossAxisTrailingEdge = correctedCrossAxisTrailingEdge(childRect);

            // Build bounds for space between the current item and the cross-axis space.
            if (std::abs(childCrossAxisLeadingEdge - currentLineCrossAxisLeadingEdge) > 1)
                populateHighlightForGapOrSpace(childMainAxisLeadingEdge, childMainAxisTrailingEdge, currentLineCrossAxisLeadingEdge, childCrossAxisLeadingEdge, flexHighlightOverlay.spaceBetweenItemsAndCrossAxisSpace);
            if (std::abs(childCrossAxisTrailingEdge - currentLineCrossAxisTrailingEdge) > 1)
                populateHighlightForGapOrSpace(childMainAxisLeadingEdge, childMainAxisTrailingEdge, currentLineCrossAxisTrailingEdge, childCrossAxisTrailingEdge, flexHighlightOverlay.spaceBetweenItemsAndCrossAxisSpace);

            // Build bounds for gaps and space between the current item and previous item (or container edge).
            if (computedMainAxisGap && previousChildMainAxisTrailingEdge != correctedMainAxisLeadingEdge(containerRect)) {
                // Regardless of flipped axises, we need to do the below calculations from left to right or top to bottom.
                float startEdge = std::fmin(previousChildMainAxisTrailingEdge, childMainAxisLeadingEdge);
                float endEdge = std::fmax(previousChildMainAxisTrailingEdge, childMainAxisLeadingEdge);

                float spaceBetweenEdgeAndGap = (endEdge - startEdge - computedMainAxisGap) / 2;

                populateHighlightForGapOrSpace(startEdge, startEdge + spaceBetweenEdgeAndGap, currentLineCrossAxisLeadingEdge, currentLineCrossAxisTrailingEdge, flexHighlightOverlay.mainAxisSpaceBetweenItemsAndGaps);
                populateHighlightForGapOrSpace(startEdge + spaceBetweenEdgeAndGap, endEdge - spaceBetweenEdgeAndGap, currentLineCrossAxisLeadingEdge, currentLineCrossAxisTrailingEdge, flexHighlightOverlay.mainAxisGaps);
                populateHighlightForGapOrSpace(endEdge - spaceBetweenEdgeAndGap, endEdge, currentLineCrossAxisLeadingEdge, currentLineCrossAxisTrailingEdge, flexHighlightOverlay.mainAxisSpaceBetweenItemsAndGaps);
            } else
                populateHighlightForGapOrSpace(previousChildMainAxisTrailingEdge, childMainAxisLeadingEdge, currentLineCrossAxisLeadingEdge, currentLineCrossAxisTrailingEdge, flexHighlightOverlay.mainAxisSpaceBetweenItemsAndGaps);

            previousChildMainAxisTrailingEdge = childMainAxisTrailingEdge;
        }
        populateHighlightForGapOrSpace(previousChildMainAxisTrailingEdge, containerMainAxisTrailingEdge, currentLineCrossAxisLeadingEdge, currentLineCrossAxisTrailingEdge, flexHighlightOverlay.mainAxisSpaceBetweenItemsAndGaps);

        // Build gaps between the current line and the previous line.
        if (computedCrossAxisGap && previousLineCrossAxisTrailingEdge != correctedCrossAxisLeadingEdge(containerRect)) {
            // Regardless of flipped axises, we need to do the below calculations from left to right or top to bottom.
            float startEdge = std::fmin(previousLineCrossAxisTrailingEdge, currentLineCrossAxisLeadingEdge);
            float endEdge = std::fmax(previousLineCrossAxisTrailingEdge, currentLineCrossAxisLeadingEdge);

            float spaceBetweenEdgeAndGap = (endEdge - startEdge - computedCrossAxisGap) / 2;

            populateHighlightForGapOrSpace(containerMainAxisLeadingEdge, containerMainAxisTrailingEdge, startEdge + spaceBetweenEdgeAndGap, endEdge - spaceBetweenEdgeAndGap, flexHighlightOverlay.crossAxisGaps);
        }

        previousLineCrossAxisTrailingEdge = currentLineCrossAxisTrailingEdge;

        currentLineChildrenRects.clear();
        currentLineCrossAxisLeadingEdge = isCrossAxisDirectionReversed ? 0.0f : std::numeric_limits<float>::max();
        currentLineCrossAxisTrailingEdge = isCrossAxisDirectionReversed ? std::numeric_limits<float>::max() : 0.0f;
    }

    return { flexHighlightOverlay };
}

} // namespace WebCore
