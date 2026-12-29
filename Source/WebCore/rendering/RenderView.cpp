/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004, 2005, 2006, 2007, 2008, 2009 Apple Inc. All rights reserved.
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
#include "RenderView.h"

#include "ContainerNodeInlines.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "Element.h"
#include "FloatQuad.h"
#include "FrameInlines.h"
#include "GraphicsContext.h"
#include "GraphicsLayerEnums.h"
#include "HTMLBodyElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLFrameSetElement.h"
#include "HTMLHtmlElement.h"
#include "HTMLIFrameElement.h"
#include "HTMLImageElement.h"
#include "HitTestResult.h"
#include "ImageQualityController.h"
#include "ImageTypes.h"
#include "LayoutBoxGeometry.h"
#include "LayoutInitialContainingBlock.h"
#include "LayoutIntegrationFormattingContextLayout.h"
#include "LayoutState.h"
#include "LegacyRenderSVGRoot.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "NodeTraversal.h"
#include "Page.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderCounter.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderGeometryMap.h"
#include "RenderIterator.h"
#include "RenderLayerBacking.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerInlines.h"
#include "RenderLayoutState.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderSVGRoot.h"
#include "RenderTreeBuilder.h"
#include "RenderWidget.h"
#include "SVGElementTypeHelpers.h"
#include "SVGSVGElement.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleDocumentScope.h"
#include "TransformState.h"
#include <wtf/SetForScope.h>
#include <wtf/StackStats.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(ADAPTIVE_DARK_MODE)
#include "Document.h"
#include "RenderObjectInlines.h"
#include <WebKitAdditions/AXCustomColorModeController.h>
#include <WebKitAdditions/PredominantPageAppearance.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderView);

static Layout::NeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk needsGridIntrinsicMinimumsToUseMinimumContributionQuirk(const RenderTreeDocumentState& documentState)
{
    return documentState.needsGridIntrinsicMinimumsToUseMinimumContributionQuirk ? Layout::NeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk::Yes : Layout::NeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk::No;
}

RenderView::RenderView(Document& document, UniqueRef<Style::ComputedStyle>&& style, const RenderTreeDocumentState& documentState, const RenderTreePageSettings& pageSettings)
    : RenderBlockFlow(Type::View, document, WTF::move(style))
    , m_frameView(*document.view())
    , m_initialContainingBlock(makeUniqueRef<Layout::InitialContainingBlock>(*this, Style::ComputedStyle::clone(this->style())))
    , m_layoutState(makeUniqueRef<Layout::LayoutState>(document, m_initialContainingBlock, Layout::LayoutState::Type::Primary, LayoutIntegration::layoutWithFormattingContextForBox, LayoutIntegration::formattingContextRootLogicalWidthForType, LayoutIntegration::formattingContextRootLogicalHeightForType, LayoutIntegration::layoutWithFormattingContextForBlockInInline))
    , m_selection(*this)
    , m_documentState(documentState)
    , m_pageSettings(pageSettings)
{
    m_layoutState->setCompatibilityMode(documentState.compatibilityMode);
    m_layoutState->setNeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk(needsGridIntrinsicMinimumsToUseMinimumContributionQuirk(documentState));
    m_layoutState->setPageSettings(pageSettings);

    // FIXME: We should find a way to enforce this at compile time.
    ASSERT(document.view());

    // init RenderObject attributes
    setInline(false);
    
    m_minContentLogicalWidthContribution = 0_lu;
    m_maxContentLogicalWidthContribution = 0_lu;

    invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);
    
    setPositionState(Style::PositionType::Absolute); // to 0,0 :)

    ASSERT(isRenderView());
}

RenderView::~RenderView()
{
    ASSERT_WITH_MESSAGE(!m_rendererCount, "All renderers should be in the process of being deleted.");
}

void RenderView::willBeDestroyed()
{
    invalidateLineLayout(InvalidationReason::InsertionOrRemoval);
    RenderBlockFlow::willBeDestroyed();
}

RenderBox::LogicalExtentComputedValues RenderView::computeLogicalHeight(LayoutUnit logicalHeight, LayoutUnit) const
{
    return { !shouldUsePrintingLayout() ? LayoutUnit(viewLogicalHeight()) : logicalHeight, 0_lu, ComputedMarginValues() };
}

inline int RenderView::viewLogicalWidth() const
{
    return writingMode().isHorizontal() ? viewWidth() : viewHeight();
}

void RenderView::updateLogicalWidth()
{
    setLogicalWidth(shouldUsePrintingLayout() ? m_pageLogicalSize->width() : LayoutUnit(viewLogicalWidth()));
}

LayoutUnit RenderView::availableLogicalHeight(AvailableLogicalHeightType) const
{
    // Make sure block progression pagination for percentages uses the column extent and
    // not the view's extent. See https://bugs.webkit.org/show_bug.cgi?id=135204.
    if (multiColumnFlow() && multiColumnFlow()->firstMultiColumnSet())
        return multiColumnFlow()->firstMultiColumnSet()->computedColumnHeight();

    Ref frameView = this->frameView();
#if PLATFORM(IOS_FAMILY)
    // Workaround for <rdar://problem/7166808>.
    if (m_documentState.isPluginDocument() && frameView->useFixedLayout())
        return frameView->fixedLayoutSize().height();
#endif
    if (auto pageAreaLogicalSize = printedPageAreaLogicalSize())
        return pageAreaLogicalSize->height();
    return isHorizontalWritingMode() ? frameView->layoutSize().height() : frameView->layoutSize().width();
}

bool RenderView::isChildAllowed(const RenderObject& child, const Style::ComputedStyle&) const
{
    return child.isRenderBox();
}

void RenderView::layout()
{
    StackStats::LayoutCheckPoint layoutCheckPoint;
    if (!m_documentState.paginated)
        m_pageLogicalSize = { };

    if (shouldUsePrintingLayout()) {
        if (!m_pageLogicalSize)
            m_pageLogicalSize = LayoutSize(logicalWidth(), 0_lu);
        m_minContentLogicalWidthContribution = m_pageLogicalSize->width();
        m_maxContentLogicalWidthContribution = m_minContentLogicalWidthContribution;
    }

    // Use calcWidth/Height to get the new width/height, since this will take the full page zoom factor into account.
    bool relayoutChildren = !shouldUsePrintingLayout() && (borderBoxWidth() != viewWidth() || borderBoxHeight() != viewHeight());
    if (relayoutChildren) {
        setChildNeedsLayout(MarkingBehavior::OnlyThis);

        for (CheckedRef box : childrenOfType<RenderBox>(*this)) {
            if (box->hasRelativeLogicalHeight()
                || box->style().logicalHeight().isPercentOrCalculated()
                || box->style().logicalMinHeight().isPercentOrCalculated()
                || box->style().logicalMaxHeight().isPercentOrCalculated()
                || box->isRenderOrLegacyRenderSVGRoot()) {
                box->setChildNeedsLayout(MarkingBehavior::OnlyThis);
            }
        }
    }

    ASSERT(!frameView().layoutContext().layoutState());
    if (!needsLayout())
        return;

    LayoutStateMaintainer statePusher(*this, { }, false, valueOrDefault(m_pageLogicalSize).height(), m_pageLogicalHeightChanged);

    m_pageLogicalHeightChanged = false;

    // FIXME: This should be called only when frame view (or the canvas we render onto) size changes.
    updateInitialContainingBlockSize();
    RenderBlockFlow::layout();

#ifndef NDEBUG
    frameView().layoutContext().checkLayoutState();
#endif
}

void RenderView::setDocumentState(const RenderTreeDocumentState& documentState)
{
    // The code that changes this state invalidates style, layout and painting as needed. For example
    // Page::setDeviceScaleFactor invalidates style and layout for the whole page.
    if (m_documentState == documentState)
        return;
    if (m_documentState.compatibilityMode != documentState.compatibilityMode)
        m_layoutState->setCompatibilityMode(documentState.compatibilityMode);
    if (m_documentState.needsGridIntrinsicMinimumsToUseMinimumContributionQuirk != documentState.needsGridIntrinsicMinimumsToUseMinimumContributionQuirk)
        m_layoutState->setNeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk(needsGridIntrinsicMinimumsToUseMinimumContributionQuirk(documentState));
    bool pixelSnappingScaleFactorChanged = m_documentState.pixelSnappingScaleFactor != documentState.pixelSnappingScaleFactor;
    m_documentState = documentState;

    // A compositing update can run between the scale change and this transfer, snapping layer geometry
    // to the old grid. Page::setPageScaleFactor does that with delegated scaling.
    if (pixelSnappingScaleFactorChanged) {
        Ref frameView = this->frameView();
        frameView->setNeedsCompositingGeometryUpdate();
        frameView->setDescendantsNeedUpdateBackingAndHierarchyTraversal();
    }
}

void RenderView::setPageSettings(const RenderTreePageSettings& pageSettings)
{
    // A settings change is applied to the render tree by the code that schedules the update, for example with a
    // full style rebuild. The scrollbar placement settings have no other invalidation, so that is done here.
    if (m_pageSettings == pageSettings)
        return;
    bool scrollbarPlacementChanged = m_pageSettings.userInterfaceDirectionPolicy != pageSettings.userInterfaceDirectionPolicy || m_pageSettings.systemLayoutDirection != pageSettings.systemLayoutDirection;
    m_pageSettings = pageSettings;
    m_layoutState->setPageSettings(pageSettings);

    if (scrollbarPlacementChanged) {
        // Boxes with scrollbars place them by these settings.
        for (CheckedRef box : descendantsOfType<RenderBox>(*this)) {
            if (CheckedPtr layer = box->layer(); layer && layer->scrollableArea()) {
                box->setNeedsLayout();
                // Sticky positions inside the scroller depend on the scrollbar side.
                layer->setSelfAndDescendantsNeedPositionUpdate();
            }
        }
    }
}

void RenderView::updateInitialContainingBlockSize()
{
    // Initial containing block has no margin/padding/border.
    m_layoutState->ensureGeometryForBox(m_initialContainingBlock).setContentBoxSize(frameView().size());
}

LayoutUnit RenderView::pageOrViewLogicalHeight() const
{
    if (shouldUsePrintingLayout())
        return m_pageLogicalSize->height();
    
    if (multiColumnFlow() && !style().hasInlineColumnAxis()) {
        if (int pageLength = frameView().pagination().pageLength)
            return pageLength;
    }

    return viewLogicalHeight();
}

LayoutUnit RenderView::clientLogicalWidthForFixedPosition() const
{
    Ref frameView = this->frameView();
    if (frameView->fixedElementsLayoutRelativeToFrame())
        return LayoutUnit((isHorizontalWritingMode() ? frameView->visibleWidth() : frameView->visibleHeight()) / protect(frameView->frame())->frameScaleFactor());

#if PLATFORM(IOS_FAMILY)
    if (frameView->useCustomFixedPositionLayoutRect())
        return isHorizontalWritingMode() ? frameView->customFixedPositionLayoutRect().width() : frameView->customFixedPositionLayoutRect().height();
#endif

    if (pageSettings().visualViewportEnabled)
        return isHorizontalWritingMode() ? frameView->layoutViewportRect().width() : frameView->layoutViewportRect().height();

    return paddingBoxLogicalWidth();
}

LayoutUnit RenderView::clientLogicalHeightForFixedPosition() const
{
    Ref frameView = this->frameView();
    if (frameView->fixedElementsLayoutRelativeToFrame())
        return LayoutUnit((isHorizontalWritingMode() ? frameView->visibleHeight() : frameView->visibleWidth()) / protect(frameView->frame())->frameScaleFactor());

#if PLATFORM(IOS_FAMILY)
    if (frameView->useCustomFixedPositionLayoutRect())
        return isHorizontalWritingMode() ? frameView->customFixedPositionLayoutRect().height() : frameView->customFixedPositionLayoutRect().width();
#endif

    if (pageSettings().visualViewportEnabled)
        return isHorizontalWritingMode() ? frameView->layoutViewportRect().height() : frameView->layoutViewportRect().width();

    return paddingBoxLogicalHeight();
}

void RenderView::mapLocalToContainer(const RenderLayerModelObject* ancestorContainer, TransformState& transformState, OptionSet<MapCoordinatesMode> mode, bool* wasFixed) const
{
    // If a container was specified, and was not nullptr or the RenderView,
    // then we should have found it by now.
    ASSERT_ARG(ancestorContainer, !ancestorContainer || ancestorContainer == this);
    ASSERT_UNUSED(wasFixed, !wasFixed || *wasFixed == (mode.contains(MapCoordinatesMode::IsFixed)));

    if (mode.contains(MapCoordinatesMode::IsFixed))
        transformState.move(toLayoutSize(frameView().scrollPositionRespectingCustomFixedPosition()));

    if (!ancestorContainer && mode.contains(MapCoordinatesMode::UseTransforms) && shouldUseTransformFromContainer(nullptr)) {
        TransformationMatrix t;
        getTransformFromContainer(LayoutSize(), t);
        transformState.applyTransform(t);
    }
}

CheckedPtr<const RenderElement> RenderView::pushMappingToContainer(const RenderLayerModelObject* ancestorToStopAt, RenderGeometryMap& geometryMap) const
{
    // If a container was specified, and was not nullptr or the RenderView,
    // then we should have found it by now.
    ASSERT_ARG(ancestorToStopAt, !ancestorToStopAt || ancestorToStopAt == this);

    LayoutPoint scrollPosition = frameView().scrollPositionRespectingCustomFixedPosition();

    if (!ancestorToStopAt && shouldUseTransformFromContainer(nullptr)) {
        TransformationMatrix t;
        getTransformFromContainer(LayoutSize(), t);
        geometryMap.pushView(this, toLayoutSize(scrollPosition), &t);
    } else
        geometryMap.pushView(this, toLayoutSize(scrollPosition));

    return nullptr;
}

void RenderView::mapAbsoluteToLocalPoint(OptionSet<MapCoordinatesMode> mode, TransformState& transformState) const
{
    if (mode & MapCoordinatesMode::UseTransforms && shouldUseTransformFromContainer(nullptr)) {
        TransformationMatrix t;
        getTransformFromContainer(LayoutSize(), t);
        transformState.applyTransform(t);
    }

    if (mode & MapCoordinatesMode::IsFixed)
        transformState.move(toLayoutSize(frameView().scrollPositionRespectingCustomFixedPosition()));
}

bool RenderView::requiresFragmentedFlow() const
{
    return frameView().pagination().mode != Pagination::Mode::Unpaginated;
}

void RenderView::computeColumnCountAndWidth()
{
    int columnWidth = contentBoxLogicalWidth();
    if (style().hasInlineColumnAxis()) {
        if (int pageLength = frameView().pagination().pageLength)
            columnWidth = pageLength;
    }
    setComputedColumnCountAndWidth(1, columnWidth);
}

CheckedPtr<RenderElement> RenderView::rendererForRootBackground() const
{
    CheckedPtr documentRenderer = downcast<RenderElement>(this->firstChild());
    if (!documentRenderer)
        return nullptr;

    if (documentRenderer->hasBackground())
        return documentRenderer;

    // We propagate the background only for HTML content.
    if (documentRenderer->elementName() != ElementName::HTML_html)
        return documentRenderer;

    if (documentRenderer->shouldApplyAnyContainment())
        return nullptr;

    if (RefPtr body = document().body()) {
        if (CheckedPtr renderer = body->renderer()) {
            if (!renderer->shouldApplyAnyContainment())
                return renderer;
        }
    }
    return documentRenderer;
}

bool RenderView::shouldRepaint(const LayoutRect& rect) const
{
    return !m_documentState.printing && !rect.isEmpty();
}

void RenderView::repaintRootContents()
{
    // The contents background could come from the root (document element) renderer.
    // If the root is not composited, repainting this RenderView should repaint it and
    // its background. But if it's composited, then the background doesn't get repainted
    // unless we explicitly repaint its layers.
    if (RefPtr rootElement = document().documentElement()) {
        if (CheckedPtr rootRenderer = dynamicDowncast<RenderLayerModelObject>(rootElement->renderer())) {
            // Only repaint if its has its own backing. Otherwise, it paints into its
            // ancestor layer (this RenderView), which we're repainting anyway.
            if (CheckedPtr rootLayer = rootRenderer->layer(); rootLayer && compositedWithOwnBackingStore(*rootLayer))
                rootLayer->setBackingNeedsRepaint(GraphicsLayerShouldClipToLayer::DoNotClip);
        }
    }

    if (layer()->isComposited()) {
        protect(layer())->setBackingNeedsRepaint(GraphicsLayerShouldClipToLayer::DoNotClip);
        return;
    }

    // Always use layoutOverflowRect() to fix rdar://problem/27182267.
    // This should be cleaned up via webkit.org/b/159913 and webkit.org/b/159914.
    CheckedPtr repaintContainer = containerForRepaint().renderer;
    repaintUsingContainer(repaintContainer.get(), computeRectForRepaint(layoutOverflowRect(), repaintContainer.get()));
}

static LayoutRect mapRepaintRectToOwnerCoordinates(LayoutRect rect, const RenderView& renderView, const RenderBox& ownerRenderer)
{
    // A dirty rect in an iframe is relative to the contents of that iframe.
    // When we traverse between parent frames and child frames, we need to make sure
    // that the coordinate system is mapped appropriately between the iframe's contents
    // and the Renderer that contains the iframe. This transformation must account for a
    // left scrollbar (if one exists).
    Ref frameView = renderView.frameView();
    rect.moveBy(-renderView.viewRect().location());
    rect.scale(frameView->frameScaleFactor());
    if (auto* ownerWidget = dynamicDowncast<RenderWidget>(ownerRenderer))
        rect.moveBy(ownerWidget->widgetContentLocation());
    else
        rect.moveBy(ownerRenderer.contentBoxRect().location());
    if (frameView->verticalScrollbar() && frameView->shouldPlaceVerticalScrollbarOnLeft())
        rect.move(LayoutSize(protect(frameView->verticalScrollbar())->occupiedWidth(), 0));
    return rect;
}

void RenderView::repaintViewRectangle(const LayoutRect& repaintRect)
{
    if (!shouldRepaint(repaintRect))
        return;

    // FIXME: enclosingRect is needed as long as we integral snap ScrollView/FrameView/RenderWidget size/position.
    auto enclosingRect = enclosingIntRect(repaintRect);
    auto viewRect = this->viewRect();

    Ref document = this->document();
    if (RefPtr ownerElement = document->ownerElement()) {
        CheckedPtr ownerBox = ownerElement->renderBox();
        if (!ownerBox)
            return;

        auto adjustedRect = intersection(enclosingRect, viewRect);
        if (adjustedRect.isEmpty())
            return;

        if (m_accumulatedRepaintRegion) {
            bool entireViewDirty = accumulateRepaintRect(enclosingIntRect(adjustedRect), enclosingIntRect(viewRect));
            if (entireViewDirty)
                frameView().layoutContext().setNeedsFullRepaint();
        } else {
            if (adjustedRect == viewRect) {
                // We know this RenderView isn't composited here, which means it has no composited descendants, so it's OK to trigger `setNeedsFullRepaint`
                // which would otherwise force all compositing layers to repaint.
                ASSERT(!isComposited());
                frameView().layoutContext().setNeedsFullRepaint();
            }

            ownerBox->repaintRectangle(mapRepaintRectToOwnerCoordinates(adjustedRect, *this, *ownerBox));
        }
        return;
    }

    frameView().addTrackedRepaintRect(snapRectToDevicePixels(repaintRect, m_documentState.deviceScaleFactor));

    if (m_accumulatedRepaintRegion)
        accumulateRepaintRect(enclosingRect, enclosingIntRect(viewRect));
    else
        frameView().repaintContentRectangle(enclosingRect);
}

bool RenderView::accumulateRepaintRect(IntRect rect, IntRect viewRect)
{
    m_accumulatedRepaintRegion->unite(rect);

    bool entireViewDirty = false;
    // Region will get slow if it gets too complex. Merge all rects so far to bounds if this happens.
    // FIXME: Maybe there should be a region type that does this automatically.
    static const unsigned maximumRepaintRegionGridSize = 16 * 16;
    if (m_accumulatedRepaintRegion->gridSize() > maximumRepaintRegionGridSize) {
        auto dirtyBounds = m_accumulatedRepaintRegion->bounds();
        auto dirtyArea = dirtyBounds.area<RecordOverflow>();
        auto viewArea = viewRect.area<RecordOverflow>();
        static constexpr auto dirtyEntireViewThreshold = 0.75f; // Derived empirically.
        if (!dirtyArea.hasOverflowed() && !viewArea.hasOverflowed() && dirtyArea.value() >= viewArea.value() * dirtyEntireViewThreshold) {
            dirtyBounds = viewRect;
            entireViewDirty = true;
        }

        m_accumulatedRepaintRegion = makeUnique<Region>(dirtyBounds);
    } else
        entireViewDirty = rect.contains(viewRect);

    return entireViewDirty;
}

void RenderView::flushAccumulatedRepaintRegion() const
{
    CheckedPtr<RenderBox> iframeOwnerRenderer;
    if (RefPtr ownerElement = document().ownerElement()) {
        iframeOwnerRenderer = ownerElement->renderBox();
        if (!iframeOwnerRenderer) {
            m_accumulatedRepaintRegion = nullptr;
            return;
        }
    }

    ASSERT(m_accumulatedRepaintRegion);
    auto repaintRects = m_accumulatedRepaintRegion->rects();
    for (auto rect : repaintRects) {
        if (iframeOwnerRenderer)
            iframeOwnerRenderer->repaintRectangle(mapRepaintRectToOwnerCoordinates(rect, *this, *iframeOwnerRenderer));
        else
            frameView().repaintContentRectangle(rect);
    }
    m_accumulatedRepaintRegion = nullptr;
}

void RenderView::repaintViewAndCompositedLayers()
{
    repaintRootContents();

    RenderLayerCompositor& compositor = this->compositor();
    if (compositor.usesCompositing())
        compositor.repaintCompositedLayers();
}

auto RenderView::computeVisibleRectsInContainer(const RepaintRects& rects, const RenderLayerModelObject* container, const VisibleRectContext&, VisibleRectState state) const -> std::optional<RepaintRects>
{
    // If a container was specified, and was not nullptr or the RenderView,
    // then we should have found it by now.
    ASSERT_ARG(container, !container || container == this);

    if (m_documentState.printing)
        return rects;

    auto adjustedRects = rects;
    if (writingMode().isBlockFlipped()) {
        // We have to convert by hand since the view's logical height has not been determined. We
        // can use the viewport width and height.
        adjustedRects.blockStartRelativeToPhysical(LayoutSize(viewWidth(), viewHeight()), writingMode().isHorizontal());
    }

    if (state.hasPositionFixedDescendant)
        adjustedRects.moveBy(frameView().scrollPositionRespectingCustomFixedPosition());

    // Apply our transform if we have one (because of full page zooming).
    if (!container && hasLayer() && layer()->transform())
        adjustedRects.transform(*layer()->transform(), documentState().deviceScaleFactor);

    return adjustedRects;
}

bool RenderView::isScrollableOrRubberbandableBox() const
{
    // The main frame might be allowed to rubber-band even if there is no content to scroll to. This is unique to
    // the main frame; subframes and overflow areas have to have content that can be scrolled to in order to rubber-band.
    LocalFrameView::Scrollability defineScrollable = frame().ownerElement() ? LocalFrameView::Scrollability::Scrollable : LocalFrameView::Scrollability::ScrollableOrRubberbandable;
    return frameView().isScrollable(defineScrollable);
}

Vector<FloatRect> RenderView::localBorderBoxRects() const
{
    // FIXME: It's weird that this gets is size from the layer.
    return { FloatRect { { }, layer()->size() } };
}

void RenderView::absoluteQuads(Vector<FloatQuad>& quads, bool* wasFixed) const
{
    if (wasFixed)
        *wasFixed = false;
    quads.append(FloatRect(FloatPoint(), layer()->size()));
}


bool RenderView::shouldUsePrintingLayout() const
{
    if (!m_documentState.printing)
        return false;
    return frameView().frame().shouldUsePrintingLayout();
}

LayoutRect RenderView::viewRect() const
{
    if (shouldUsePrintingLayout())
        return LayoutRect(LayoutPoint(), borderBoxSize());
    return frameView().visibleContentRect(ScrollableArea::LegacyIOSDocumentVisibleRect);
}

IntRect RenderView::unscaledDocumentRect() const
{
    LayoutRect overflowRect(layoutOverflowRect());
    blockStartRelativeToPhysical(overflowRect);
    return snappedIntRect(overflowRect);
}

bool RenderView::rootBackgroundIsEntirelyFixed() const
{
    if (CheckedPtr rootBackgroundRenderer = rendererForRootBackground())
        return Style::hasEntirelyFixedBackground(rootBackgroundRenderer->style().backgroundLayers());
    return false;
}

bool RenderView::shouldPaintBaseBackground() const
{
    Ref document = this->document();
    Ref frameView = this->frameView();

    // Fill with a base color if we're the root document.
    if (frameView->frame().isMainFrame())
        return !frameView->isTransparent();

    if (auto* ownerElement = document->ownerElement(); ownerElement && ownerElement->hasTagName(HTMLNames::frameTag))
        return true;

    // Locate the <body> element using the DOM. This is easier than trying
    // to crawl around a render tree with potential :before/:after content and
    // anonymous blocks created by inline <body> tags etc. We can locate the <body>
    // render object very easily via the DOM.
    RefPtr body = document->bodyOrFrameset();

    // SVG documents and XML documents with SVG root nodes are transparent.
    if (!body)
        return !document->hasSVGRootNode();

    // Can't scroll a frameset document anyway.
    if (is<HTMLFrameSetElement>(*body))
        return true;

    if (RefPtr parentFrame = frameView->frame().parent()) {
        if (auto* documentLoader = document->loader(); documentLoader && documentLoader->isInitialAboutBlank() == IsInitialAboutBlank::Yes) {
            // https://github.com/w3c/csswg-drafts/issues/9624#issuecomment-1944425637
            // > RESOLVED: initial about:blank iframes are always transparent
            return false;
        }

        if (RefPtr parentFrameView = parentFrame->virtualView()) {
            // iframes should fill with a base color if the used color scheme of the
            // element and the used color scheme of the embedded document’s root
            // element do not match.
            bool useDarkAppearance = parentFrameView->appearanceOfOwnerElementOfChildFrame(protect(frameView->frame())).contains(FrameOwnerElementAppearance::IsDark);
            if (frameView->useDarkAppearance() != useDarkAppearance)
                return !frameView->isTransparent();
        }
    }

    return false;
}

bool RenderView::rootElementShouldPaintBaseBackground() const
{
    RefPtr documentElement = document().documentElement();
    if (RenderElement* rootRenderer = documentElement ? documentElement->renderer() : nullptr) {
        // The document element's renderer is currently forced to be a block, but may not always be.
        auto* rootBox = dynamicDowncast<RenderBox>(*rootRenderer);
        if (rootBox && rootBox->hasLayer()) {
            RenderLayer* layer = rootBox->layer();
            if (layer->isolatesBlending() || layer->isBackdropRoot())
                return false;
        }
    }
    return shouldPaintBaseBackground();
}
    
LayoutRect RenderView::unextendedBackgroundRect() const
{
    // FIXME: What is this? Need to patch for new columns?
    return unscaledDocumentRect();
}
    
LayoutRect RenderView::backgroundRect() const
{
    // FIXME: New columns care about this?
    Ref frameView = this->frameView();
    if (frameView->hasExtendedBackgroundRectForPainting())
        return frameView->extendedBackgroundRectForPainting();

    return unextendedBackgroundRect();
}

IntRect RenderView::documentRect() const
{
    FloatRect overflowRect(unscaledDocumentRect());
    if (isTransformed())
        overflowRect = protect(layer())->currentTransform().mapRect(overflowRect);
    return IntRect(overflowRect);
}

int RenderView::viewHeight() const
{
    int height = 0;
    if (!shouldUsePrintingLayout()) {
        Ref frameView = this->frameView();
        height = frameView->layoutHeight();
        height = frameView->useFixedLayout() ? ceilf(style().usedZoom() * float(height)) : height;
    }
    return height;
}

int RenderView::viewWidth() const
{
    int width = 0;
    if (!shouldUsePrintingLayout()) {
        Ref frameView = this->frameView();
        width = frameView->layoutWidth();
        width = frameView->useFixedLayout() ? ceilf(style().usedZoom() * float(width)) : width;
    }
    return width;
}

int RenderView::viewLogicalHeight() const
{
    int height = writingMode().isHorizontal() ? viewHeight() : viewWidth();
    return height;
}

void RenderView::setPageLogicalSize(LayoutSize size)
{
    if (m_pageLogicalSize == size)
        return;

    if (!m_pageLogicalSize || m_pageLogicalSize->height() != size.height())
        m_pageLogicalHeightChanged = true;

    m_pageLogicalSize = size;
    // Viewport units resolve against the page area while printing.
    protect(document())->updateViewportUnitsOnResize();
}

std::optional<LayoutSize> RenderView::printedPageAreaLogicalSize() const
{
    if (!shouldUsePrintingLayout() || !m_pageLogicalSize || m_pageLogicalSize->isEmpty())
        return std::nullopt;
    return m_pageLogicalSize;
}

FloatSize RenderView::sizeForCSSSmallViewportUnits() const
{
    return frameView().sizeForCSSSmallViewportUnits();
}

FloatSize RenderView::sizeForCSSLargeViewportUnits() const
{
    return frameView().sizeForCSSLargeViewportUnits();
}

FloatSize RenderView::sizeForCSSDynamicViewportUnits() const
{
    return frameView().sizeForCSSDynamicViewportUnits();
}

FloatSize RenderView::sizeForCSSDefaultViewportUnits() const
{
    return frameView().sizeForCSSDefaultViewportUnits();
}

Node* RenderView::nodeForHitTest() const
{
    return document().documentElement();
}

void RenderView::updateHitTestResult(HitTestResult& result, const LayoutPoint& point) const
{
    if (result.innerNode())
        return;

    if (multiColumnFlow()) {
        if (CheckedPtr firstMultiColumnSet = multiColumnFlow()->firstMultiColumnSet())
            return firstMultiColumnSet->updateHitTestResult(result, point);
    }

    if (RefPtr node = nodeForHitTest()) {
        result.setInnerNode(node.get());
        if (!result.innerNonSharedNode())
            result.setInnerNonSharedNode(node.get());

        LayoutPoint adjustedPoint = point;
        offsetForContents(adjustedPoint);

        result.setLocalPoint(adjustedPoint);
    }
}

bool RenderView::usesCompositing() const
{
    return m_compositor && m_compositor->usesCompositing();
}

RenderLayerCompositor& RenderView::compositor()
{
    if (!m_compositor)
        lazyInitialize(m_compositor, makeUnique<RenderLayerCompositor>(*this));

    return *m_compositor;
}

void RenderView::setIsInWindow(bool isInWindow)
{
    if (m_compositor)
        m_compositor->setIsInWindow(isInWindow);
}

ImageQualityController& RenderView::imageQualityController()
{
    if (!m_imageQualityController)
        lazyInitialize(m_imageQualityController, makeUnique<ImageQualityController>(*this));
    return *m_imageQualityController;
}

void RenderView::registerForVisibleInViewportCallback(RenderElement& renderer)
{
    ASSERT(!m_visibleInViewportRenderers.contains(renderer));
    m_visibleInViewportRenderers.add(renderer);
}

void RenderView::unregisterForVisibleInViewportCallback(RenderElement& renderer)
{
    ASSERT(m_visibleInViewportRenderers.contains(renderer));
    m_visibleInViewportRenderers.remove(renderer);
}

void RenderView::updateVisibleViewportRect(const IntRect& visibleRect)
{
    resumePausedImageAnimationsIfNeeded(visibleRect);

    for (CheckedRef renderer : m_visibleInViewportRenderers) {
        auto state = visibleRect.intersects(enclosingIntRect(renderer->absoluteClippedOverflowRectForRepaint())) ? VisibleInViewportState::Yes : VisibleInViewportState::No;
        renderer->setVisibleInViewportState(state);
    }
}

void RenderView::addRendererWithPausedImageAnimations(RenderElement& renderer)
{
    ASSERT(!renderer.hasPausedImageAnimations() || m_renderersWithPausedImageAnimation.contains(renderer));

    renderer.setHasPausedImageAnimations(true);
    m_renderersWithPausedImageAnimation.add(renderer);
}

void RenderView::removeRendererWithPausedImageAnimations(RenderElement& renderer)
{
    ASSERT(renderer.hasPausedImageAnimations());
    ASSERT(m_renderersWithPausedImageAnimation.contains(renderer));

    renderer.setHasPausedImageAnimations(false);
    m_renderersWithPausedImageAnimation.remove(renderer);
}

void RenderView::resumePausedImageAnimationsIfNeeded(const IntRect& visibleRect)
{
    Vector<SingleThreadWeakPtr<RenderElement>, 10> toRemove;
    for (CheckedRef renderer : m_renderersWithPausedImageAnimation) {
        if (renderer->repaintForPausedImageAnimationsIfNeeded(visibleRect))
            toRemove.append(renderer.get());
    }
    for (auto& renderer : toRemove)
        removeRendererWithPausedImageAnimations(protect(*renderer));

    m_SVGSVGElementsWithPausedImageAnimation.removeIf([&](auto& svgSvgElement) {
        return svgSvgElement.resumePausedAnimationsIfNeeded(visibleRect);
    });
}

NODELETE static SVGSVGElement* svgSvgElementFrom(RenderElement& renderElement)
{
    if (auto* svgSvgElement = dynamicDowncast<SVGSVGElement>(renderElement.element()))
        return svgSvgElement;
    if (auto* svgRoot = dynamicDowncast<RenderSVGRoot>(renderElement))
        return &svgRoot->svgSVGElement();
    if (auto* svgRoot = dynamicDowncast<LegacyRenderSVGRoot>(renderElement))
        return &svgRoot->svgSVGElement();

    return nullptr;
}

void RenderView::updatePlayStateForAllAnimations(const IntRect& visibleRect)
{
    bool animationEnabled = page().imageAnimationEnabled();
    for (CheckedRef renderElement : descendantsOfType<RenderElement>(*this)) {
        bool needsRepaint = false;
        bool shouldAnimate = animationEnabled && renderElement->isVisibleInDocumentRect(visibleRect);
        bool hasPausedAnimation = renderElement->hasPausedImageAnimations();
        bool shouldResume = shouldAnimate && hasPausedAnimation;
        bool shouldPause = !hasPausedAnimation;
        bool hasAnimation = false;

        RefPtr imageElement = dynamicDowncast<HTMLImageElement>(renderElement->element());
        renderElement->forEachStyleImage([&](Style::Image& image) {
            if (image.drawsSVGImage()) {
                if (shouldResume)
                    image.startAnimation();
                else if (shouldPause)
                    image.stopAnimation();
                hasAnimation = true;
            } else if (image.isAnimated()) {
                // Override any individual animation play state that may have been set.
                if (imageElement)
                    imageElement->setAnimationOverride(ImageAnimationOverride::None);
                else
                    image.clearAnimationOverride();

                // Animations of this type require a repaint to be paused or resumed.
                if (shouldResume || shouldPause)
                    needsRepaint = true;
                hasAnimation = true;
            }
        });

        if (hasAnimation && shouldResume)
            removeRendererWithPausedImageAnimations(renderElement);
        else if (hasAnimation && shouldPause)
            addRendererWithPausedImageAnimations(renderElement);

        if (needsRepaint)
            renderElement->repaint();

        if (RefPtr svgSvgElement = svgSvgElementFrom(renderElement)) {
            if (shouldAnimate) {
                svgSvgElement->unpauseAnimations();
                m_SVGSVGElementsWithPausedImageAnimation.remove(*svgSvgElement);
            } else {
                svgSvgElement->pauseAnimations();
                m_SVGSVGElementsWithPausedImageAnimation.add(*svgSvgElement);
            }
        }
    }
}

RenderView::RepaintRegionAccumulator::RepaintRegionAccumulator(RenderView* view)
{
    if (!view)
        return;

    m_wasAccumulatingRepaintRegion = !!view->m_accumulatedRepaintRegion;
    if (!m_wasAccumulatingRepaintRegion)
        view->m_accumulatedRepaintRegion = makeUnique<Region>();
    m_view = *view;
}

RenderView::RepaintRegionAccumulator::~RepaintRegionAccumulator()
{
    if (m_wasAccumulatingRepaintRegion)
        return;
    if (CheckedPtr view = m_view)
        view->flushAccumulatedRepaintRegion();
}

unsigned RenderView::pageNumberForBlockProgressionOffset(int offset) const
{
    int columnNumber = 0;
    const Pagination& pagination = page().pagination();
    if (pagination.mode == Pagination::Mode::Unpaginated)
        return columnNumber;
    
    bool progressionIsInline = false;
    bool progressionIsReversed = false;
    
    if (multiColumnFlow()) {
        progressionIsInline = multiColumnFlow()->progressionIsInline();
        progressionIsReversed = multiColumnFlow()->progressionIsReversed();
    } else
        return columnNumber;
    
    if (!progressionIsInline) {
        if (!progressionIsReversed)
            columnNumber = (pagination.pageLength + pagination.gap - offset) / (pagination.pageLength + pagination.gap);
        else
            columnNumber = offset / (pagination.pageLength + pagination.gap);
    }

    return columnNumber;
}

unsigned RenderView::pageCount() const
{
    const Pagination& pagination = page().pagination();
    if (pagination.mode == Pagination::Mode::Unpaginated)
        return 0;
    
    if (multiColumnFlow() && multiColumnFlow()->firstMultiColumnSet())
        return multiColumnFlow()->firstMultiColumnSet()->columnCount();

    return 0;
}

void RenderView::registerBoxWithScrollSnapPositions(const RenderBox& box)
{
    m_boxesWithScrollSnapPositions.add(box);
}

void RenderView::unregisterBoxWithScrollSnapPositions(const RenderBox& box)
{
    m_boxesWithScrollSnapPositions.remove(box);
}

void RenderView::registerContainerQueryBox(const RenderBox& box)
{
    m_containerQueryBoxes.add(box);
}

void RenderView::unregisterContainerQueryBox(const RenderBox& box)
{
    m_containerQueryBoxes.remove(box);
}

void RenderView::registerScrollStateQueryBox(const RenderBox& box)
{
    m_scrollStateQueryBoxes.add(box);
}

void RenderView::unregisterScrollStateQueryBox(const RenderBox& box)
{
    m_scrollStateQueryBoxes.remove(box);
}

void RenderView::registerAnchor(const RenderBoxModelObject& renderer)
{
    if (m_anchors.add(renderer).isNewEntry)
        m_newlyRegisteredAnchors.add(renderer);
}

void RenderView::unregisterAnchor(const RenderBoxModelObject& renderer)
{
    m_anchors.remove(renderer);
    m_newlyRegisteredAnchors.remove(renderer);
}

SingleThreadWeakHashSet<const RenderBoxModelObject> RenderView::takeNewlyRegisteredAnchors()
{
    return std::exchange(m_newlyRegisteredAnchors, { });
}

void RenderView::registerPositionTryBox(const RenderBox& box)
{
    m_positionTryBoxes.add(box);
}

void RenderView::unregisterPositionTryBox(const RenderBox& box)
{
    m_positionTryBoxes.remove(box);

    // Explicitly forget the last successful position option here, so if the box
    // ever comes back (i.e display: none to non-none), we don't accidentally reuse
    // the last successful position option.
    if (auto styleable = Styleable::fromRenderer(box))
        protect(document().styleScope())->forgetLastSuccessfulPositionOptionIndex(*styleable);
}

void RenderView::addCounterNeedingUpdate(RenderCounter& renderer)
{
    m_countersNeedingUpdate.add(renderer);
}

SingleThreadWeakHashSet<RenderCounter> RenderView::takeCountersNeedingUpdate()
{
    return std::exchange(m_countersNeedingUpdate, { });
}

void RenderView::addRendererNeedingCounterNodes(RenderElement& renderer)
{
    m_renderersNeedingCounterNodes.add(renderer);
}

SingleThreadWeakHashSet<RenderElement> RenderView::takeRenderersNeedingCounterNodes()
{
    return std::exchange(m_renderersNeedingCounterNodes, { });
}

SingleThreadWeakPtr<RenderBlockFlow> RenderView::viewTransitionContainingBlock() const
{
    return m_viewTransitionContainingBlock;
}

void RenderView::setViewTransitionContainingBlock(RenderBlockFlow& renderer)
{
    m_viewTransitionContainingBlock = renderer;
}

void RenderView::addViewTransitionGroup(const AtomString& name, RenderBox& group)
{
    m_viewTransitionGroups.set(name, &group);
}

void RenderView::removeViewTransitionGroup(const AtomString& name)
{
    m_viewTransitionGroups.remove(name);
}

RenderBox* RenderView::viewTransitionGroupForName(const AtomString& name)
{
    return m_viewTransitionGroups.get(name);
}

#if ENABLE(ADAPTIVE_DARK_MODE)
// The controller is created lazily, so a document that never turns automatic dark mode on never
// allocates one. Once it exists it keeps being driven even after the mode is switched off, so that it
// gets the chance to clear its side tables and invalidate the styles that depended on them.
static CheckedPtr<AXCustomColorModeController> axCustomColorModeControllerForUpdate(Document& document)
{
    if (CheckedPtr controller = document.axCustomColorModeControllerIfExists())
        return controller;

    if (!document.settings().axCustomColorModeEnabled())
        return nullptr;

    return &document.axCustomColorModeController();
}

void RenderView::adjustAXCustomColorModeAfterLayout()
{
    page().updatePredominantPageAppearanceIfNeeded(PredominantPageAppearanceStage::AfterFirstLayout);

    if (CheckedPtr controller = axCustomColorModeControllerForUpdate(document()))
        controller->adjustAfterLayout(*this);
}

DidInvalidateStyle RenderView::updateForSmartImageResizer()
{
    if (CheckedPtr controller = axCustomColorModeControllerForUpdate(document()))
        return controller->updateImageGrids(*this);

    return DidInvalidateStyle::No;
}

void RenderView::registerImageForSmartImageResizer(RenderImage& image)
{
    // Only ever reached with the feature enabled (see RenderImage::insertedIntoTree).
    document().axCustomColorModeController().registerImage(image);
}

void RenderView::unregisterImageForSmartImageResizer(RenderImage& image)
{
    // Called from RenderImage::willBeDestroyed unconditionally, so it must not create a controller.
    if (CheckedPtr controller = document().axCustomColorModeControllerIfExists())
        controller->unregisterImage(image);
}

void RenderView::rebuildImagesForSmartImageResizer()
{
    if (CheckedPtr controller = axCustomColorModeControllerForUpdate(document()))
        controller->rebuildImages(*this);
}

void RenderView::setSmartImageResizerNeedsUpdate()
{
    // No controller means nothing is registered, so there are no grids to recompute. Callers do not have
    // to check first: an image-grid pass with nothing registered clears the tables and returns.
    if (CheckedPtr controller = document().axCustomColorModeControllerIfExists())
        controller->setImageGridsNeedUpdate();
}
#endif

} // namespace WebCore
