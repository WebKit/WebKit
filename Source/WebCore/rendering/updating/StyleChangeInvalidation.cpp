/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "StyleChangeInvalidation.h"

#include "AXObjectCache.h"
#include "AnchorPositionEvaluator.h"
#include "AutoTableLayout.h"
#include "ContainerNodeInlines.h"
#include "ContentVisibilityDocumentState.h"
#include "Document.h"
#include "ElementInlines.h"
#include "EventHandler.h"
#include "FixedTableLayout.h"
#include "HTMLCanvasElement.h"
#include "HTMLInputElement.h"
#include "HTMLMediaElement.h"
#include "HTMLModelElement.h"
#include "HTMLTextFormControlElement.h"
#include "HTMLVideoElement.h"
#include "InlineWalker.h"
#include "InspectorInstrumentation.h"
#include "LayoutIntegrationBoxTreeUpdater.h"
#include "LayoutIntegrationLineLayout.h"
#include "LegacyRenderSVGModelObject.h"
#include "LegacyRenderSVGPath.h"
#include "LegacyRenderSVGResourceContainer.h"
#include "LegacyRenderSVGResourceFilterPrimitive.h"
#include "LegacyRenderSVGRoot.h"
#include "LocalFrame.h"
#include "LocalFrameViewInlines.h"
#include "LocalFrameViewLayoutContext.h"
#include "Logging.h"
#include "Page.h"
#include "PlacedFloats.h"
#include "RenderAncestorIterator.h"
#include "RenderBlockFlow.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBox.h"
#include "RenderChildIterator.h"
#include "RenderCounter.h"
#include "RenderDeprecatedFlexibleBox.h"
#include "RenderDescendantIterator.h"
#include "RenderElement.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderFragmentedFlow.h"
#include "RenderGrid.h"
#include "RenderHTMLCanvas.h"
#include "RenderImage.h"
#include "RenderLayer.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerModelObject.h"
#include "RenderLayerScrollableArea.h"
#include "RenderListBox.h"
#include "RenderListItem.h"
#include "RenderMathMLBlock.h"
#include "RenderMathMLOperator.h"
#include "RenderMathMLRoot.h"
#include "RenderMathMLToken.h"
#include "RenderMedia.h"
#include "RenderMediaInlines.h"
#include "RenderMenuList.h"
#include "RenderModel.h"
#include "RenderObjectDocument.h"
#include "RenderObjectInlines.h"
#include "RenderObjectNode.h"
#include "RenderReplaced.h"
#include "RenderSVGBlock.h"
#include "RenderSVGGradientStop.h"
#include "RenderSVGInline.h"
#include "RenderSVGInlineText.h"
#include "RenderSVGModelObject.h"
#include "RenderSVGPath.h"
#include "RenderSVGResourceClipper.h"
#include "RenderSVGResourceFilterPrimitive.h"
#include "RenderSVGResourceGradient.h"
#include "RenderSVGShape.h"
#include "RenderSVGText.h"
#include "RenderScrollbar.h"
#include "RenderScrollbarPart.h"
#include "RenderScrollbarTheme.h"
#include "RenderTable.h"
#include "RenderTableCell.h"
#include "RenderTableCol.h"
#include "RenderTableRow.h"
#include "RenderTableSection.h"
#include "RenderTextControl.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTextFragment.h"
#include "RenderTreeBuilderRuby.h"
#include "RenderVideo.h"
#include "RenderView.h"
#include "RenderViewTransitionCapture.h"
#include "RenderWidget.h"
#include "SVGElementTypeHelpers.h"
#include "SVGFEDiffuseLightingElement.h"
#include "SVGFEDropShadowElement.h"
#include "SVGFEFloodElement.h"
#include "SVGFESpecularLightingElement.h"
#include "SVGNames.h"
#include "SVGPathElement.h"
#include "SVGRenderSupport.h"
#include "SVGResourcesCache.h"
#include "ScrollAnchoringController.h"
#include "ScrollableArea.h"
#include "ScrollbarsController.h"
#include "Settings.h"
#include "StyleColorResolver.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleContainmentChecker.h"
#include "StyleFillLayers.h"
#include "StyleImage.h"
#include "StyleShapeOutside.h"
#include "TextControlInnerElements.h"
#include "TextManipulationController.h"
#include <wtf/ZippedRange.h>

#if ENABLE(SPATIAL_PORTAL)
#include "ElementAncestorIteratorInlines.h"
#include "SpatialPortalController.h"
#include "StylePortalTransform.h"
#include "TypedElementDescendantIteratorInlines.h"
#endif

namespace WebCore {

StyleChangeInvalidation::StyleChangeInvalidation(RenderElement& renderer, Style::Difference diff)
    : m_renderer(renderer)
    , m_diff(diff)
{
}

void StyleChangeInvalidation::invalidateBeforeChange(const Style::ComputedStyle& newStyle)
{
    invalidateCanvasBackground(newStyle);

    if (!m_renderer->hasInitializedStyle())
        return;
    CheckedRef oldStyle = m_renderer->style();

    invalidateLineLayout(newStyle);
    invalidateContainingBlockForPositionChange(oldStyle, newStyle);
    invalidateOutOfFlowDescendants(oldStyle, newStyle);
    clearClipRects(oldStyle, newStyle);
    dirtyVisibleContentStatus(oldStyle, newStyle);
    invalidateEventRegion(oldStyle, newStyle);
    invalidateEnclosingFragmentedFlowInfo(oldStyle, newStyle);
}

void StyleChangeInvalidation::invalidateAfterChange(const Style::ComputedStyle* oldStyle)
{
    updateRenderer(oldStyle);
    updateChildren(oldStyle);
    invalidateDependents(oldStyle);
}

void StyleChangeInvalidation::updateRenderer(const Style::ComputedStyle* oldStyle)
{
    initializeLoadedImage(oldStyle);
    invalidateLayoutForStyleDifference(oldStyle);
    updateLayer(oldStyle);
    updateOutlineAuto(oldStyle);

    // This reads whether the box needs layout, so it runs before anything below marks the box for other reasons, as
    // RenderBox::styleDidChange() did before its subclasses' styleDidChange().
    removePercentHeightDescendantAndMarkStaticPosition(oldStyle);

    invalidateSVGCachedGeometry(oldStyle);
    updateControlPart();
#if ENABLE(SMART_IMAGE_RESIZER)
    invalidateSmartImageResizer(oldStyle);
#endif
    updateShapeOutside(oldStyle);
#if ENABLE(SPATIAL_PORTAL)
    updateSpatialPortal(oldStyle);
#endif
    updateImageAltTextSize();
    updateTableLayout(oldStyle);
    updateMenuListOptionsWidth(oldStyle);
    updateListBoxOptionsWidth(oldStyle);
    updateViewForWritingModeChange(oldStyle);
#if ENABLE(MATHML)
    invalidateMathMLGlyphs(oldStyle);
#endif
}

void StyleChangeInvalidation::updateChildren(const Style::ComputedStyle* oldStyle)
{
    invalidateTextControlInnerRenderers();
    restyleAnonymousChildren(oldStyle);
}

void StyleChangeInvalidation::invalidateDependents(const Style::ComputedStyle* oldStyle)
{
    invalidateLayout(oldStyle);
    updateRegistrations(oldStyle);
    invalidateSVGResources(oldStyle);
    updateScrollbars(oldStyle);
    notifyViewOfRootOrBodyStyleChange(oldStyle);
    updateWidget(oldStyle);
    notifyElement(oldStyle);
    invalidateQuotesAndCounters(oldStyle);
    invalidateScrollAnchoring(oldStyle);
    invalidateAncestorBackgroundObscuration();
    notifyAccessibilityOfInertOrVisibilityChange(oldStyle);
    notifyTextManipulationController();
    invalidateRenderingDependentRegions(oldStyle);
#if !PLATFORM(IOS_FAMILY)
    scheduleCursorUpdate(oldStyle);
#endif
    updateImageClients(oldStyle);
}

void StyleChangeInvalidation::invalidateTextAfterChange(RenderText& text, Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    CheckedRef newStyle = text.style();

    // There is no need to ever schedule repaints from a style change of a text run, since
    // we already did this for the parent of the text run.
    // We do have to schedule layouts, though, since a style change can force us to
    // need to relayout.
    if (diff == Style::DifferenceResult::Layout)
        text.setNeedsLayoutAndInvalidateContentLogicalWidths();

    if (!oldStyle || oldStyle->fontCascade().useBackslashAsYenSymbol() != newStyle->fontCascade().useBackslashAsYenSymbol())
        text.setUseBackslashAsYenSymbol(text.computeUseBackslashAsYenSymbol());

    auto needsRenderedTextUpdateOnly = [&] {
        if (!oldStyle)
            return text.useBackslashAsYenSymbol() || !newStyle->textTransform().isNone() || newStyle->textSecurity() != TextSecurity::None;
        if (oldStyle->fontCascade().useBackslashAsYenSymbol() != newStyle->fontCascade().useBackslashAsYenSymbol())
            return true;
        if (oldStyle->textTransform() != newStyle->textTransform())
            return true;
        if (oldStyle->textSecurity() != newStyle->textSecurity())
            return true;
        return !newStyle->textTransform().isNone() && oldStyle->usedLocale() != newStyle->usedLocale();
    };
    if (needsRenderedTextUpdateOnly())
        text.updateRenderedText();
    else if (!oldStyle) {
        // The box is new, so no inline items refer to its content yet.
        text.updateLayoutBoxContent();
    } else {
        auto fontChanged = !oldStyle->fontCascadeEqual(newStyle);
        // Measuring depends on the font and white-space collapsing, and on the first-line font, see inheritStyleFromParent(). It
        // follows them even while live content waits for its inline items to change.
        if (fontChanged || oldStyle->collapseWhiteSpace() != newStyle->collapseWhiteSpace())
            LayoutIntegration::BoxTreeUpdater::updateSimplifiedMeasuring(text);
        // The secure text disc depends on the font.
        if (fontChanged && newStyle->textSecurity() != TextSecurity::None)
            text.layoutBoxContentDidChange();
        auto combinedTextMayHaveChanged = oldStyle->textCombine() != newStyle->textCombine()
            || (newStyle->textCombine() != TextCombine::None && (fontChanged || oldStyle->writingMode() != newStyle->writingMode()));
        if (combinedTextMayHaveChanged && LayoutIntegration::BoxTreeUpdater::updateCombinedText(text) && LayoutIntegration::LineLayout::containing(text)) {
            // Combined text is a single inline item.
            if (CheckedPtr container = LayoutIntegration::LineLayout::blockContainer(text))
                container->invalidateLineLayout(RenderBlockFlow::InvalidationReason::ContentChange);
        }
    }

    text.setHorizontalWritingMode(newStyle->writingMode().isHorizontal());

    if (CheckedPtr fragment = dynamicDowncast<RenderTextFragment>(text)) {
        // 'quotes' and the content language pick the quote mark.
        if (fragment->quoteType() && diff >= Style::DifferenceResult::Layout)
            fragment->view().setHasQuotesNeedingUpdate(true);
    }

    auto invalidateSVGInlineText = [&] {
        CheckedPtr svgInlineText = dynamicDowncast<RenderSVGInlineText>(text);
        if (!svgInlineText)
            return;
        svgInlineText->updateScaledFont();
        if (oldStyle && (oldStyle->writingMode() != newStyle->writingMode() || oldStyle->unicodeBidi() != newStyle->unicodeBidi()))
            svgInlineText->setHasValidTextMetrics(false);

        bool newPreserves = RenderSVGInlineText::preservesSegmentBreaks(newStyle);
        bool oldPreserves = oldStyle && RenderSVGInlineText::preservesSegmentBreaks(*oldStyle);
        if (oldPreserves && !newPreserves) {
            svgInlineText->setText(RenderSVGInlineText::applySVGWhitespaceRules(svgInlineText->originalText(), false), true);
            return;
        }

        if (!oldPreserves && newPreserves) {
            svgInlineText->setText(RenderSVGInlineText::applySVGWhitespaceRules(svgInlineText->originalText(), true), true);
            return;
        }

        if (diff != Style::DifferenceResult::Layout)
            return;

        // The text metrics may be influenced by style changes.
        if (CheckedPtr textAncestor = RenderSVGText::locateRenderSVGTextAncestor(*svgInlineText))
            textAncestor->setNeedsLayout();
    };
    invalidateSVGInlineText();
}

inline void RenderCounter::rendererStyleChanged(RenderElement& renderer, const Style::ComputedStyle* oldStyle, const Style::ComputedStyle& newStyle)
{
    if ((!oldStyle || oldStyle->usedCounterDirectives().map.isEmpty()) && newStyle.usedCounterDirectives().map.isEmpty())
        return;

    rendererStyleChangedSlowCase(renderer, oldStyle, newStyle);
}

#if ENABLE(SPATIAL_PORTAL)
static bool isNestedInsideSpatialPortal(const Element& element)
{
    for (Ref ancestor : ancestorsOfType<Element>(element)) {
        if (ancestor->establishesSpatialPortal())
            return true;
    }
    return false;
}

static PortalActionKind portalActionKind(PortalActionType portalAction)
{
    switch (portalAction) {
    case PortalActionType::None:
        return PortalActionKind::None;
    case PortalActionType::Orbit:
        return PortalActionKind::Orbit;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

// `portal-action: orbit` requires `auto` to be part of the `portal-transform`.
static PortalActionKind usedPortalActionKind(PortalActionKind portalAction, const Style::PortalTransform& portalTransform)
{
    if (!portalTransform.hasAuto())
        return PortalActionKind::None;
    return portalAction;
}

static void pushSpatialPortalProperties(Element& element, const RenderBox& box)
{
    auto& style = box.style();
    if (CheckedPtr controller = element.spatialPortalController()) {
        controller->updatePortalTransform(box);
        controller->setPortalAction(usedPortalActionKind(portalActionKind(style.portalAction()), style.portalTransform()));
    }
}

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
static void notifyEnvironmentMapStyleDidChange(Element& element)
{
    if (CheckedPtr controller = element.spatialPortalController())
        controller->environmentMapStyleDidChange();
}
#endif

static void updateSpatialPortalController(Element& element)
{
    bool hadController = element.establishesSpatialPortal();

    CheckedPtr box = dynamicDowncast<RenderBox>(element.renderer());
    if (box && box->style().spatial() == SpatialType::Portal && !isNestedInsideSpatialPortal(element))
        element.ensureSpatialPortalController();
    else
        element.clearSpatialPortalController();

    if (box && hadController != element.establishesSpatialPortal()) {
        pushSpatialPortalProperties(element, *box);
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
        notifyEnvironmentMapStyleDidChange(element);
#endif

        if (CheckedPtr layer = box->layer()) {
            layer->setNeedsCompositingConfigurationUpdate();
            layer->setDescendantsNeedCompositingRequirementsTraversal();
        }
    }
}

static void spatialPortalStyleDidChange(Element& element)
{
    updateSpatialPortalController(element);

    for (Ref descendant : descendantsOfType<Element>(element)) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(descendant->renderer()); box && box->style().spatial() == SpatialType::Portal)
            updateSpatialPortalController(descendant);
    }

    for (Ref model : descendantsOfType<HTMLModelElement>(element))
        model->spatialPortalContextDidChange();
}
#endif

static bool effectiveVisibilityOrZIndexChanged(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    return Style::effectiveVisibility(oldStyle) != Style::effectiveVisibility(newStyle) || oldStyle.usedZIndex() != newStyle.usedZIndex();
}

static void markCellDirtyWhenCollapsedBorderChanges(RenderTableCell* cell)
{
    if (!cell)
        return;
    cell->setNeedsLayoutAndInvalidateContentLogicalWidths();
}

NODELETE static bool borderWidthChanged(const Style::ComputedStyle* oldStyle, const Style::ComputedStyle* newStyle)
{
    return Style::effectiveBorderWidths(*oldStyle).left() != Style::effectiveBorderWidths(*newStyle).left()
        || Style::effectiveBorderWidths(*oldStyle).top() != Style::effectiveBorderWidths(*newStyle).top()
        || Style::effectiveBorderWidths(*oldStyle).right() != Style::effectiveBorderWidths(*newStyle).right()
        || Style::effectiveBorderWidths(*oldStyle).bottom() != Style::effectiveBorderWidths(*newStyle).bottom();
}

// Static, relative and sticky boxes share their containing block (RenderObject::containingBlockForPositionType()), so only
// out-of-flow and floating boxes change containing blocks or block lists with their position or float.
static bool isOutOfFlowOrFloatingBoxWithStyle(const RenderElement& renderer, const Style::ComputedStyle& style)
{
    return is<RenderBox>(renderer) && (style.hasOutOfFlowPosition() || style.floating() != Float::None);
}

void StyleChangeInvalidation::invalidateCanvasBackground(const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    if (!is<RenderBox>(renderer))
        return;
    CheckedRef view = renderer->view();
    if (!renderer->hasInitializedStyle()) {
        if (renderer->isBody())
            view->repaintRootContents();
        return;
    }
    // The background of the root element or the body element could propagate up to
    // the canvas. Issue full repaint, when our style changes substantially.
    if (m_diff < Style::DifferenceResult::Repaint || (!renderer->isDocumentElementRenderer() && !renderer->isBody()))
        return;
    view->repaintRootContents();
    if (Style::hasEntirelyFixedBackground(protect(renderer->style())->backgroundLayers()) != Style::hasEntirelyFixedBackground(newStyle.backgroundLayers()))
        protect(view->compositor())->rootLayerConfigurationChanged();
}

void StyleChangeInvalidation::invalidateLineLayout(const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    if (m_diff < Style::DifferenceResult::Repaint)
        return;
    if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderer)) {
        // FIXME: It is highly unlikely that a style mutation has effect on both the formatting context the box lives in
        // and the one it establishes but calling only one would require to come up with a list of properties that only affects one or the other.
        if (CheckedPtr inlineLayout = blockFlow->inlineLayout())
            inlineLayout->rootStyleWillChange(*blockFlow, newStyle);
    }
    if (CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(renderer))
        lineLayout->styleWillChange(renderer, newStyle, m_diff);
}

void StyleChangeInvalidation::invalidateContainingBlockForPositionChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    if (!isOutOfFlowOrFloatingBoxWithStyle(renderer, oldStyle) && !isOutOfFlowOrFloatingBoxWithStyle(renderer, newStyle))
        return;
    CheckedRef box = downcast<RenderBox>(renderer);

    // When a layout hint happens and an object's position style changes, we have to do a layout
    // to dirty the render tree using the old position value now.
    if (m_diff == Style::DifferenceResult::Layout && box->parent() && oldStyle.position() != newStyle.position()) {
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(box); blockFlow && blockFlow->containsFloats() && !blockFlow->isFloating() && !blockFlow->isOutOfFlowPositioned() && newStyle.hasOutOfFlowPosition())
            blockFlow->markAllDescendantsWithFloatsForLayout();

        if (!oldStyle.hasOutOfFlowPosition() && newStyle.hasOutOfFlowPosition()) {
            // We are about to go out of flow. Before that takes place, we need to mark the
            // current containing block chain for preferred widths recalculation.
            box->setNeedsLayoutAndInvalidateContentLogicalWidths();
            if (CheckedPtr flexContainer = dynamicDowncast<RenderFlexibleBox>(box->parent()))
                flexContainer->flexItemWillBeRemoved(box.get());
            if (isInTopLayerOrBackdrop(oldStyle, protect(box->element()).get())) {
                // Since top layer's containing block is driven by the associated element's state (see Element::isInTopLayerOrBackdrop)
                // and this state is set before the style changes, dirtying ancestors starting from the box fails to mark the current ancestor chain properly.
                protect(box->parent())->setChildNeedsLayout();
            }
        } else
            box->scheduleLayout(protect(box->markContainingBlocksForLayout()));

        if (oldStyle.position() != Style::PositionType::Static && newStyle.hasOutOfFlowPosition())
            protect(box->parent())->setChildNeedsLayout();
    }

    auto shouldRemoveFromBlockLists = [&] {
        if (box->isFloating())
            return oldStyle.floating() != newStyle.floating() || newStyle.hasOutOfFlowPosition();
        return box->isOutOfFlowPositioned() && oldStyle.position() != newStyle.position();
    };
    if (shouldRemoveFromBlockLists())
        box->removeFloatingOrOutOfFlowChildFromBlockLists();
}

void StyleChangeInvalidation::invalidateOutOfFlowDescendants(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    if (CheckedPtr boxModelObject = dynamicDowncast<RenderBoxModelObject>(renderer))
        boxModelObject->removeOutOfFlowBoxesIfNeededOnStyleChange(oldStyle, newStyle);
}

void StyleChangeInvalidation::clearClipRects(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(renderer);
    if (!layerModelObject || m_diff != Style::DifferenceResult::RepaintLayer || !renderer->parent() || oldStyle.clip() == newStyle.clip())
        return;
    protect(layerModelObject->layer())->clearClipRectsIncludingDescendants();
}

void StyleChangeInvalidation::dirtyVisibleContentStatus(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    // Keep layer hierarchy visibility bits up to date if visibility or skipped content state changes.
    if (Style::effectiveVisibility(oldStyle) != Style::effectiveVisibility(newStyle)) {
        if (CheckedPtr layer = renderer->enclosingLayer())
            layer->dirtyVisibleContentStatusIncludingAncestors();
    }

    if (oldStyle.usedContentVisibility() != newStyle.usedContentVisibility()) {
        if (CheckedPtr layer = renderer->enclosingLayer())
            layer->dirtyVisibleContentStatus();
    }
}

void StyleChangeInvalidation::invalidateEventRegion(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    auto needsInvalidateEventRegion = [&] {
        if (oldStyle.usedPointerEvents() != newStyle.usedPointerEvents())
            return true;
#if ENABLE(TOUCH_ACTION_REGIONS)
        if (oldStyle.usedTouchAction() != newStyle.usedTouchAction())
            return true;
#endif
        if (oldStyle.eventListenerRegionTypes() != newStyle.eventListenerRegionTypes())
            return true;
#if ENABLE(EDITABLE_REGION)
        bool wasEditable = oldStyle.usedUserModify() != UserModify::ReadOnly;
        bool isEditable = newStyle.usedUserModify() != UserModify::ReadOnly;
        if (wasEditable != isEditable)
            return protect(renderer->page())->shouldBuildEditableRegion();
#endif
        return false;
    };
    if (!needsInvalidateEventRegion())
        return;
    // Usually the event region gets updated as a result of paint invalidation. Here we need to request an update explicitly.
    if (CheckedPtr layer = renderer->enclosingLayer())
        layer->invalidateEventRegion(RenderLayer::EventRegionInvalidationReason::Style);
}

void StyleChangeInvalidation::invalidateEnclosingFragmentedFlowInfo(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    CheckedRef renderer = m_renderer;
    if (renderer->fragmentedFlowState() == RenderObject::FragmentedFlowState::NotInsideFlow)
        return;
    ASSERT(renderer->enclosingFragmentedFlow());
    if (oldStyle.position() == newStyle.position())
        return;
    CheckedPtr newContainingBlock = RenderObject::containingBlockForPositionType(newStyle.position(), renderer);
    ASSERT(renderer->containingBlock() && newContainingBlock);
    if (renderer->containingBlock() == newContainingBlock || !newContainingBlock)
        return;
    if (CheckedPtr enclosingFragmentedFlow = renderer->enclosingFragmentedFlow(); enclosingFragmentedFlow && !newContainingBlock->isDescendantOf(enclosingFragmentedFlow.get()))
        enclosingFragmentedFlow->removeFlowChildInfo(renderer);
}

void StyleChangeInvalidation::initializeLoadedImage(const Style::ComputedStyle* oldStyle)
{
    if (CheckedPtr image = dynamicDowncast<RenderImage>(m_renderer); image && !oldStyle)
        image->initializeLoadedImage(protect(image->styleImage()));
}

#if ENABLE(SMART_IMAGE_RESIZER)
void StyleChangeInvalidation::invalidateSmartImageResizer(const Style::ComputedStyle* oldStyle)
{
    if (CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer); box && box->imageResizerNeedsUpdateAfterStyleChange(oldStyle))
        box->view().setSmartImageResizerNeedsUpdate();
}
#endif

#if ENABLE(SPATIAL_PORTAL)
void StyleChangeInvalidation::updateSpatialPortal(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();

    auto scheduleAnchorUpdate = [&] {
        if (!is<RenderLayerModelObject>(renderer) || !oldStyle)
            return;
        if (oldStyle->positionAnchor() == newStyle->positionAnchor() && oldStyle->positionContext() == newStyle->positionContext())
            return;
        RefPtr parentElement = renderer->element() ? renderer->element()->parentElement() : nullptr;
        if (CheckedPtr controller = parentElement ? parentElement->spatialPortalController() : nullptr)
            controller->scheduleAnchorUpdate();
    };
    scheduleAnchorUpdate();

    auto notifySpatialAbsoluteInsetChange = [&] {
        if (!oldStyle || !is<RenderLayerModelObject>(renderer))
            return;
        if (newStyle->position() != Style::PositionType::SpatialAbsolute || !newStyle->hasSpatialPortalAncestor())
            return;
        bool insetsChanged = oldStyle->left() != newStyle->left()
            || oldStyle->right() != newStyle->right()
            || oldStyle->top() != newStyle->top()
            || oldStyle->bottom() != newStyle->bottom()
            || oldStyle->insetFront() != newStyle->insetFront()
            || oldStyle->insetBack() != newStyle->insetBack()
            || oldStyle->position() != newStyle->position();
        if (!insetsChanged)
            return;
        if (RefPtr element = renderer->element()) {
            for (Ref ancestor : ancestorsOfType<Element>(*element)) {
                if (CheckedPtr controller = ancestor->spatialPortalController()) {
                    controller->spatialAbsoluteChildInsetsDidChange();
                    break;
                }
            }
        }
    };
    notifySpatialAbsoluteInsetChange();

    auto updatePortal = [&] {
        CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
        RefPtr element = box ? box->element() : nullptr;
        if (!element)
            return;
        auto oldSpatial = oldStyle ? oldStyle->spatial() : SpatialType::None;
        if (oldSpatial != newStyle->spatial())
            spatialPortalStyleDidChange(*element);

        if (newStyle->spatial() != SpatialType::Portal)
            return;
        pushSpatialPortalProperties(*element, *box);
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
        if (!oldStyle || oldStyle->environmentMap() != newStyle->environmentMap())
            notifyEnvironmentMapStyleDidChange(*element);
#endif
    };
    updatePortal();

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    if (CheckedPtr model = dynamicDowncast<RenderModel>(renderer); model && (!oldStyle || newStyle->environmentMap() != oldStyle->environmentMap()))
        protect(model->modelElement())->environmentMapStyleDidChange();
#endif
}
#endif

void StyleChangeInvalidation::updateImageAltTextSize()
{
    CheckedPtr image = dynamicDowncast<RenderImage>(m_renderer);
    if (!image || !image->needsToSetSizeForAltText())
        return;
    if (!image->altText().isEmpty() && image->setImageSizeForAltText(protect(image->cachedImage())))
        image->repaintOrMarkForLayout(ImageSizeChangeForAltText);
    image->setNeedsToSetSizeForAltText(false);
}

void StyleChangeInvalidation::updateControlPart()
{
    if (CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer))
        box->updateControlPartAfterStyleChange();
}

void StyleChangeInvalidation::updateShapeOutside(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer);
    if (!box)
        return;
    CheckedRef newStyle = box->style();
    // shape-outside only applies to floats.
    if (!isOutOfFlowOrFloatingBoxWithStyle(*box, newStyle) && !(oldStyle && isOutOfFlowOrFloatingBoxWithStyle(*box, *oldStyle)))
        return;
    if ((oldStyle && !oldStyle->shapeOutside().isNone()) || !newStyle->shapeOutside().isNone())
        box->updateShapeOutsideInfoAfterStyleChange(newStyle, oldStyle, m_diff);
}

void StyleChangeInvalidation::updateTableLayout(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr table = dynamicDowncast<RenderTable>(m_renderer);
    if (!table)
        return;
    CheckedRef newStyle = table->style();

    auto zoom = newStyle->usedZoomForLength();
    // In the collapsed border model, there is no cell spacing.
    bool collapseBorders = table->collapseBorders();
    table->setBorderSpacing(LayoutUnit { collapseBorders ? 0 : Style::evaluate<float>(newStyle->borderHorizontalSpacing(), zoom) }, LayoutUnit { collapseBorders ? 0 : Style::evaluate<float>(newStyle->borderVerticalSpacing(), zoom) });

    bool oldFixedTableLayout = oldStyle && oldStyle->isFixedTableLayout();
    if (table->hasTableLayout() && newStyle->isFixedTableLayout() == oldFixedTableLayout)
        return;

    // According to the CSS2 spec, you only use fixed table layout if an explicit width is specified on the table. Auto width implies auto table layout.
    if (newStyle->isFixedTableLayout()) {
        table->setTableLayout(makeUnique<FixedTableLayout>(table.get()));
        return;
    }
    auto invalidateAllTableCellsContentLogicalWidths = [&] {
        if (!table->hasTableLayout())
            return;
        // Fixed table layout sets min/max preferred widths to clean without actually computing them (see FixedTableLayout::calcWidthArray).
        for (CheckedRef section : childrenOfType<RenderTableSection>(*table)) {
            for (CheckedPtr row = section->firstRow(); row; row = row->nextRow()) {
                for (CheckedPtr cell = row->firstCell(); cell; cell = cell->nextCell())
                    cell->invalidateContentLogicalWidths();
            }
        }
    };
    invalidateAllTableCellsContentLogicalWidths();
    table->setTableLayout(makeUnique<AutoTableLayout>(table.get()));
}

void StyleChangeInvalidation::updateMenuListOptionsWidth(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr menuList = dynamicDowncast<RenderMenuList>(m_renderer);
    if (!menuList)
        return;
    if (oldStyle && oldStyle->fontCascadeEqual(protect(menuList->style())))
        return;
    menuList->updateOptionsWidth();
    menuList->setOptionsChanged(false);
}

void StyleChangeInvalidation::updateListBoxOptionsWidth(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr listBox = dynamicDowncast<RenderListBox>(m_renderer);
    if (!listBox)
        return;
    if (oldStyle && oldStyle->fontCascadeEqual(protect(listBox->style())) && oldStyle->textTransform() == listBox->style().textTransform())
        return;
    listBox->setOptionsChanged();
    // Before the list box is attached, HTMLFormControlElement::didAttachRenderers() calls updateFromElement().
    if (listBox->parent())
        listBox->updateFromElement();
}

void StyleChangeInvalidation::updateViewForWritingModeChange(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr renderView = dynamicDowncast<RenderView>(m_renderer);
    if (!renderView || !oldStyle)
        return;
    CheckedRef newStyle = renderView->style();

    bool writingModeChanged = newStyle->writingMode().computedWritingMode() != oldStyle->writingMode().computedWritingMode();
    bool directionChanged = newStyle->writingMode().bidiDirection() != oldStyle->writingMode().bidiDirection();

    if ((writingModeChanged || directionChanged) && renderView->frameView().pagination().mode != Pagination::Mode::Unpaginated)
        renderView->updateColumnProgressionFromStyle(newStyle);

    if (directionChanged)
        renderView->frameView().topContentDirectionDidChange();
}

#if ENABLE(MATHML)
void StyleChangeInvalidation::invalidateMathMLGlyphs(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    if (CheckedPtr mathOperator = dynamicDowncast<RenderMathMLOperator>(renderer)) {
        mathOperator->resetMathOperator();
        mathOperator->resetStretchSize();
        // MathML displaystyle can affect isLargeOperatorInDisplayStyle()
        if (oldStyle && mathOperator->style().mathStyle() != oldStyle->mathStyle() && !mathOperator->isAnonymous())
            mathOperator->updateTokenContent();
        return;
    }
    if (CheckedPtr token = dynamicDowncast<RenderMathMLToken>(renderer)) {
        token->setMathVariantGlyphDirty();
        return;
    }
    if (CheckedPtr root = dynamicDowncast<RenderMathMLRoot>(renderer))
        root->resetRadicalOperator();
}
#endif

void StyleChangeInvalidation::invalidateTextControlInnerRenderers()
{
    CheckedPtr textControl = dynamicDowncast<RenderTextControl>(m_renderer);
    if (!textControl)
        return;
    Ref formControlElement = textControl->textFormControlElement();

    if (m_diff == Style::DifferenceResult::RepaintIfText || m_diff == Style::DifferenceResult::Repaint) {
        // Repaint is expected to be propagated down to the shadow tree when non-inherited style property changes
        // (e.g. text-decoration-color) since that's where the value actually takes effect.
        if (RefPtr innerText = formControlElement->innerTextElement()) {
            if (CheckedPtr innerTextRenderer = innerText->renderer())
                innerTextRenderer->repaint();
        }
    }

    CheckedPtr singleLine = dynamicDowncast<RenderTextControlSingleLine>(*textControl);
    if (!singleLine)
        return;
    Ref input = downcast<HTMLInputElement>(formControlElement);

    // We may have set the width and the height in the old style in layout().
    // Reset them now to avoid getting a spurious layout hint.
    auto resetSizeSetByLayout = [](const RefPtr<HTMLElement>& element) {
        CheckedPtr renderer = element ? element->renderer() : nullptr;
        if (!renderer)
            return;
        CheckedRef style = renderer->mutableStyle();
        style->setHeight(CSS::Keyword::Auto { });
        style->setWidth(CSS::Keyword::Auto { });
    };
    resetSizeSetByLayout(input->innerBlockElement());
    resetSizeSetByLayout(input->containerElement());

    if (m_diff != Style::DifferenceResult::Layout)
        return;
    if (CheckedPtr innerTextRenderer = singleLine->innerTextRenderer())
        innerTextRenderer->setNeedsLayout(MarkingBehavior::ContainingBlockChain);
    if (RefPtr placeholder = input->placeholderElement()) {
        if (CheckedPtr placeholderRenderer = placeholder->renderer())
            placeholderRenderer->setNeedsLayout(MarkingBehavior::ContainingBlockChain);
    }
}

void StyleChangeInvalidation::restyleAnonymousChildren(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;

    enum class AnonymousChildren : bool { All, BlockAndRuby };
    auto restyle = [&](AnonymousChildren anonymousChildren) {
        // FIXME: We could save this call when the change only affected non-inherited properties.
        CheckedRef parentStyle = renderer->style();
        for (CheckedRef elementChild : childrenOfType<RenderElement>(renderer.get())) {
            if (!elementChild->isAnonymous() || elementChild->style().pseudoElementType() || elementChild->isViewTransitionContainingBlock())
                continue;

            auto display = elementChild->style().display();
            bool isBlockOrRuby = is<RenderBlock>(elementChild) || display == Style::DisplayType::InlineRuby || display == Style::DisplayType::RubyBase;
            if (anonymousChildren == AnonymousChildren::BlockAndRuby && !isBlockOrRuby)
                continue;

            // RenderFragmentedFlows are updated through RenderBlockFlow::updateStylesForColumnChildren().
            if (is<RenderFragmentedFlow>(elementChild))
                continue;

            auto newStyle = [&] {
                if (display == Style::DisplayType::RubyBase || display == Style::DisplayType::InlineRuby)
                    return createAnonymousStyleForRuby(parentStyle, display);
                return Style::ComputedStyle::createAnonymousStyleWithDisplay(parentStyle, display);
            }();

            if (parentStyle->specifiesColumns()) {
                if (elementChild->style().specifiesColumns())
                    newStyle->inheritColumnPropertiesFrom(parentStyle);
                if (elementChild->style().columnSpan() == ColumnSpan::All)
                    newStyle->setColumnSpan(ColumnSpan::All);
            }

            renderer->updateAnonymousChildStyle(newStyle);

            elementChild->setStyle(WTF::move(newStyle));
        }
    };

    if (renderer->isRenderTable() || renderer->isRenderTableSection() || renderer->isRenderTableRow())
        restyle(AnonymousChildren::All);
    else if (is<RenderBlock>(renderer) || renderer->isInlineBox())
        restyle(AnonymousChildren::BlockAndRuby);

    if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderer); blockFlow && blockFlow->multiColumnFlow())
        blockFlow->updateStylesForColumnChildren(oldStyle);
}

void StyleChangeInvalidation::invalidateLayoutForStyleDifference(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    if (!renderer->parent())
        return;

    CheckedRef newStyle = renderer->style();
    if (m_diff == Style::DifferenceResult::Layout || m_diff == Style::DifferenceResult::Overflow) {
        RenderCounter::rendererStyleChanged(renderer, oldStyle, newStyle);

        // If the object already needs layout, then setNeedsLayout won't do
        // any work. But if the containing block has changed, then we may need
        // to mark the new containing blocks for layout. The change that can
        // directly affect the containing block of this object is a change to
        // the position style.
        if (renderer->needsLayout() && oldStyle && oldStyle->position() != newStyle->position()
            && (isOutOfFlowOrFloatingBoxWithStyle(renderer, *oldStyle) || isOutOfFlowOrFloatingBoxWithStyle(renderer, newStyle)))
            renderer->scheduleLayout(protect(renderer->markContainingBlocksForLayout()));
    }

    renderer->setNeedsLayoutForStyleDifference(m_diff, oldStyle);

    // In paginated layout, descendants with page auto use this page value, and their break points are checked when their parent lays out.
    if (oldStyle && oldStyle->pageName() != newStyle->pageName() && renderer->documentState().paginated) {
        for (CheckedRef descendant : descendantsOfType<RenderBox>(renderer.get()))
            descendant->setNeedsLayout(MarkingBehavior::OnlyThis);
    }
}

void StyleChangeInvalidation::updateLayer(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(m_renderer);
    if (!layerModelObject)
        return;
    CheckedRef newStyle = layerModelObject->style();

    // Whether the canvas is HDR depends on the dynamic range limit, and that decides whether it needs its own layer.
    if (CheckedPtr canvas = dynamicDowncast<RenderHTMLCanvas>(*layerModelObject); canvas && (!oldStyle || newStyle->dynamicRangeLimit() != oldStyle->dynamicRangeLimit()))
        protect(canvas->canvasElement())->dynamicRangeLimitDidChange(newStyle->dynamicRangeLimit().toPlatformDynamicRangeLimit());

    auto hadLayer = layerModelObject->hasLayer();
    auto layerWasSelfPainting = hadLayer && layerModelObject->layer()->isSelfPaintingLayer();

    // Read before updateCachedNominalTransform() and RenderLayer::styleChanged() refresh the transform.
    auto previousSVGTransform = oldStyle ? layerModelObject->nominalTransformBeforeStyleChange(*oldStyle) : std::nullopt;

    if (CheckedPtr svgModelObject = dynamicDowncast<RenderSVGModelObject>(*layerModelObject))
        svgModelObject->updateCachedNominalTransform();

    bool gainedOrLostLayer = false;
    if (layerModelObject->requiresLayer()) {
        if (layerModelObject->createLayerIfAllowed())
            gainedOrLostLayer = true;
    } else if (layerModelObject->layer() && layerModelObject->layer()->parent()) {
        gainedOrLostLayer = true;
        if (oldStyle && oldStyle->usedBlendMode() != BlendMode::Normal)
            layerModelObject->layer()->willRemoveChildWithBlendMode();
        // For CSS renderers every transform-related property forces a layer, so reaching the
        // layer-removal branch means there is no transform and these flags can be cleared. Under
        // LBSE a plain 2D SVG transform needs no layer, so an SVG renderer can lose its layer while
        // still being transformed. updateFromStyle() already set the correct flags for it, so
        // leave them untouched here.
        if (!layerModelObject->isSVGLayerAwareRenderer()) {
            layerModelObject->setHasTransformRelatedProperty(false);
            layerModelObject->setHasSVGTransform(false);
        }
        layerModelObject->setHasReflection(false);

        layerModelObject->removeOnlyThisLayerWithRepaint();
        layerModelObject->updateCachedNominalTransform();
        auto wasTransformed = oldStyle && (layerModelObject->isRenderBox() || layerModelObject->isSVGLayerAwareRenderer()) && (oldStyle->affectsTransform() || layerModelObject->hasSVGTransform());
        if (wasTransformed)
            layerModelObject->setNeedsLayoutAndInvalidateContentLogicalWidths();
    }

    if (gainedOrLostLayer)
        InspectorInstrumentation::didAddOrRemoveScrollbars(*layerModelObject);

    if (layerModelObject->layer()) {
        protect(layerModelObject->layer())->styleChanged(m_diff, oldStyle);
        if (hadLayer && layerModelObject->layer()->isSelfPaintingLayer() != layerWasSelfPainting)
            layerModelObject->setChildNeedsLayout();
    }

    if (previousSVGTransform)
        layerModelObject->markSVGTextForRelayoutIfScaleChanged(*previousSVGTransform, layerModelObject->nominalTransform());

    if (is<RenderSVGModelObject>(*layerModelObject)) {
        // A non-layer renderer with a clip-path or a mask is an atomic paint boundary, so rebuild the
        // enclosing layer's DOM-order paint cache when either is added or removed.
        if (oldStyle && (oldStyle->clipPath().isNone() != newStyle->clipPath().isNone() || oldStyle->hasMask() != newStyle->hasMask())) {
            if (CheckedPtr layer = layerModelObject->enclosingLayer(); layer && layer->isSVGLayer())
                layer->dirtyChildrenInDOMOrderForSVG();
        }
    }

    // Ensure that descendants with layers are rooted within the clipper's layer.
    if (is<RenderSVGResourceClipper>(*layerModelObject) && layerModelObject->hasLayer())
        protect(layerModelObject->layer())->setIsOpportunisticStackingContext(true);

    if (is<RenderViewTransitionCapture>(*layerModelObject) && oldStyle && (oldStyle->visibility() != newStyle->visibility() || oldStyle->isForceHidden() != newStyle->isForceHidden()) && layerModelObject->hasLayer())
        layerModelObject->layer()->setNeedsCompositingLayerConnection();
}

void StyleChangeInvalidation::updateOutlineAuto(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    // A new renderer has no children to flag and has not painted. Children attached later take the flag from their parent,
    // see RenderTreeBuilder::attachToRenderElementInternal().
    if (!oldStyle || !renderer->parent())
        return;

    bool hadOutlineAuto = oldStyle->outlineStyle() == OutlineStyle::Auto;
    bool hasOutlineAuto = renderer->style().outlineStyle() == OutlineStyle::Auto;
    if (hasOutlineAuto == hadOutlineAuto)
        return;
    renderer->updateOutlineAutoAncestor(hasOutlineAuto);
    renderer->issueRepaintForOutlineAuto(hasOutlineAuto ? renderer->usedStyle().outlineSize() : Style::effectiveOutlineSize(*oldStyle, oldStyle->usedZoomForLength(), renderer->documentState().deviceScaleFactor));
}

void StyleChangeInvalidation::removePercentHeightDescendantAndMarkStaticPosition(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer);
    if (!oldStyle || !box || !box->needsLayout())
        return;
    RenderBlock::removePercentHeightDescendant(*box);

    // Normally we can do optimized positioning layout for absolute/fixed positioned objects. There is one special case, however, which is
    // when the positioned object's margin-before is changed. In this case the parent has to get a layout in order to run margin collapsing
    // to determine the new static position.
    CheckedRef newStyle = box->style();
    if (box->isOutOfFlowPositioned() && newStyle->hasStaticBlockPosition(box->isHorizontalWritingMode()) && oldStyle->marginBefore() != newStyle->marginBefore()
        && box->parent() && !box->parent()->normalChildNeedsLayout())
        protect(box->parent())->setChildNeedsLayout();
}

void StyleChangeInvalidation::invalidateSVGCachedGeometry(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();

    auto invalidateLegacyBoundariesAndTransform = [&] {
        if (m_diff != Style::DifferenceResult::Layout || renderer->pageSettings().layerBasedSVGEngineEnabled)
            return;
        if (!is<LegacyRenderSVGModelObject>(renderer) && !is<LegacyRenderSVGRoot>(renderer) && !is<RenderSVGInline>(renderer) && !is<RenderSVGBlock>(renderer))
            return;
        renderer->invalidateCachedBoundaries();

        auto transformChanged = [&] {
            if (is<LegacyRenderSVGModelObject>(renderer))
                return newStyle->affectsTransform() || (oldStyle && oldStyle->affectsTransform());
            if (!is<RenderSVGText>(renderer))
                return false;
            if (!oldStyle)
                return newStyle->affectsTransform();
            return oldStyle->affectsTransform() != newStyle->affectsTransform()
                || oldStyle->transform() != newStyle->transform()
                || oldStyle->translate() != newStyle->translate()
                || oldStyle->scale() != newStyle->scale()
                || oldStyle->rotate() != newStyle->rotate()
                || oldStyle->offsetPath() != newStyle->offsetPath();
        };
        if (transformChanged())
            renderer->setNeedsTransformUpdate();
    };
    invalidateLegacyBoundariesAndTransform();

    // Box decorations may have appeared/disappeared - recompute status.
    if (CheckedPtr legacyRoot = dynamicDowncast<LegacyRenderSVGRoot>(renderer); legacyRoot && m_diff == Style::DifferenceResult::Repaint)
        legacyRoot->setHasBoxDecorations(legacyRoot->hasVisibleBoxDecorationStyle());

    if (CheckedPtr shape = dynamicDowncast<RenderSVGShape>(renderer); shape && oldStyle && m_diff == Style::DifferenceResult::Layout)
        shape->setNeedsShapeUpdate();

    CheckedPtr svgModelObject = dynamicDowncast<RenderSVGModelObject>(renderer);
    if (!svgModelObject)
        return;

    if (!oldStyle
        || oldStyle->transformOrigin() != newStyle->transformOrigin()
        || oldStyle->usedZoomForLength().value != newStyle->usedZoomForLength().value)
        svgModelObject->invalidateCachedTransformOrigin();

    if (!oldStyle || m_diff < Style::DifferenceResult::Repaint)
        return;

    auto visualOverflowStyleChanged = [&] {
        // Stroke properties affect stroke bounding box
        if (newStyle->strokeWidth() != oldStyle->strokeWidth()
            || newStyle->capStyle() != oldStyle->capStyle()
            || newStyle->joinStyle() != oldStyle->joinStyle()
            || newStyle->strokeMiterLimit() != oldStyle->strokeMiterLimit())
            return true;

        // Outline properties
        if (newStyle->outlineStyle() != oldStyle->outlineStyle()
            || Style::effectiveOutlineWidth(newStyle) != Style::effectiveOutlineWidth(*oldStyle)
            || Style::effectiveOutlineOffset(newStyle) != Style::effectiveOutlineOffset(*oldStyle))
            return true;

        // Resource references (clip-path, mask, filter)
        if (newStyle->clipPath() != oldStyle->clipPath()
            || newStyle->maskLayers() != oldStyle->maskLayers()
            || newStyle->filter() != oldStyle->filter())
            return true;

        // Marker references
        if (newStyle->markerStart() != oldStyle->markerStart()
            || newStyle->markerMid() != oldStyle->markerMid()
            || newStyle->markerEnd() != oldStyle->markerEnd())
            return true;

        return false;
    };
    if (!visualOverflowStyleChanged())
        return;

    svgModelObject->invalidateCachedVisualOverflowRect();
    // The old area was repainted before the change. Unless layout follows, repaint the new one too.
    CheckedPtr layer = svgModelObject->layer();
    if (layer) {
        layer->setSelfAndDescendantsNeedPositionUpdate();
        layer->setRepaintStatus(RepaintStatus::NeedsFullRepaint);
    }
    // A layer position update never repaints an SVG container itself, only its contents.
    if ((!layer || layer->shouldSkipRepaintAfterLayoutForSVG()) && !svgModelObject->needsLayout())
        svgModelObject->repaint();
}

void StyleChangeInvalidation::invalidateLayout(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();

    auto invalidateIntrinsicSizeForZoomChange = [&] {
        CheckedPtr replaced = dynamicDowncast<RenderReplaced>(renderer);
        if (!replaced)
            return;
        auto previousUsedZoom = oldStyle ? oldStyle->usedZoom() : Style::evaluate<float>(Style::ComputedStyle::initialZoom());
        if (previousUsedZoom != newStyle->usedZoom())
            replaced->intrinsicSizeChanged();
    };

    if (!oldStyle) {
        invalidateIntrinsicSizeForZoomChange();
        return;
    }

    auto invalidateEnclosingScrollSnapContainer = [&] {
        if (!is<RenderLayerModelObject>(renderer) || oldStyle->scrollSnapDataEquivalent(newStyle))
            return;
        // A single-axis scroll container in between makes the snap containers in each axis differ.
        CheckedPtr horizontalScrollSnapBox = renderer->enclosingScrollableContainer(BoxAxis::Horizontal);
        if (horizontalScrollSnapBox)
            horizontalScrollSnapBox->setNeedsLayout();
        if (CheckedPtr verticalScrollSnapBox = renderer->enclosingScrollableContainer(BoxAxis::Vertical); verticalScrollSnapBox && verticalScrollSnapBox != horizontalScrollSnapBox)
            verticalScrollSnapBox->setNeedsLayout();
    };
    invalidateEnclosingScrollSnapContainer();

    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    if (!box)
        return;
    CheckedPtr block = dynamicDowncast<RenderBlock>(*box);
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*box);

    if (block && block->isLegend() && oldStyle->floating() == Float::None && newStyle->floating() != Float::None)
        block->setIsExcludedFromNormalLayout(false);

    if (RenderBlock::hasPercentHeightContainerMap() && box->firstChild() && oldStyle->writingMode().isHorizontal() != newStyle->writingMode().isHorizontal())
        RenderBlock::clearPercentHeightDescendantsFrom(*box);

    box->updateGridPositionAfterStyleChange(newStyle, oldStyle);

    auto invalidateStaticPositionForDisplayChange = [&] {
        if (!box->isOutOfFlowPositioned() || oldStyle->originalDisplay().isBlockType() == newStyle->originalDisplay().isBlockType())
            return;
        if (CheckedPtr ancestor = RenderObject::containingBlockForPositionType(Style::PositionType::Static, *box)) {
            ancestor->setNeedsLayout();
            ancestor->setOutOfFlowChildNeedsStaticPositionLayout();
        }
    };
    invalidateStaticPositionForDisplayChange();

    auto invalidateForFlowChange = [&] {
        if (oldStyle->hasOutOfFlowPosition() == newStyle->hasOutOfFlowPosition())
            return;
        box->clearGridAreaContentSize();
        // Absolutely positioned children of a flex/grid box are out-of-flow, and thus, not flex/grid items. This means that we need to clear
        // any override content size set by our container, because it would likely be incorrect after the style change.
        if (box->isOutOfFlowPositioned() && box->parent() && box->parent()->style().display().isFlexibleBoxIncludingDeprecatedOrGridFormattingContextBox())
            box->clearOverridingSize();
        if (CheckedPtr containingBlock = box->containingBlock(); containingBlock && oldStyle->hasOutOfFlowPosition()) {
            // When going from out-of-flow to inflow, the containing block gains new descendant content and its preferred width becomes invalid.
            containingBlock->setNeedsLayoutAndInvalidateContentLogicalWidths();
        }
    };
    invalidateForFlowChange();

    invalidateIntrinsicSizeForZoomChange();

    auto invalidateReplacedContent = [&] {
        CheckedPtr replaced = dynamicDowncast<RenderReplaced>(*box);
        if (!replaced)
            return;
        // object-view-box affects the element's natural size, so layout is needed when
        // dimensions are auto. With explicit sizing, a repaint suffices (see StyleDifference.cpp).
        bool objectViewBoxChanged = newStyle->objectViewBox() != oldStyle->objectViewBox();
        if (objectViewBoxChanged && (newStyle->logicalWidth().isAuto() || newStyle->logicalHeight().isAuto() || newStyle->logicalMinWidth().isAuto() || newStyle->logicalMinHeight().isAuto()))
            replaced->setNeedsLayout();

        if (CheckedPtr image = dynamicDowncast<RenderImage>(*replaced); image && m_diff == Style::DifferenceResult::Layout) {
            if (oldStyle->imageOrientation() != newStyle->imageOrientation())
                image->repaintOrMarkForLayout(ImageSizeChangeNone);
#if ENABLE(MULTI_REPRESENTATION_HEIC)
            else if (image->isMultiRepresentationHEIC() && oldStyle->fontCascade() != newStyle->fontCascade())
                image->repaintOrMarkForLayout(ImageSizeChangeNone);
#endif
        }

#if ENABLE(VIDEO)
        if (CheckedPtr video = dynamicDowncast<RenderVideo>(*replaced)) {
            if (newStyle->objectFit() != oldStyle->objectFit())
                video->setNeedsLayout();
            // The layout above only covers an object-view-box change when a dimension is auto, since the view box can affect the natural size in that case.
            // With explicit sizing the compositing layer's cached crop rect and video gravity still need to be refreshed, which a plain repaint won't do on its own.
            if (objectViewBoxChanged) {
                if (!video->needsLayout())
                    video->contentChanged(ContentChangeType::Video);
#if ENABLE(VIDEO_PRESENTATION_MODE)
                // Propagate the change to VideoPresentationInterfaceMac's cached hasObjectViewBox(),
                // which drives PiP video gravity, so a style change made while already in an active
                // fullscreen/PiP session doesn't leave it stale; see HTMLMediaElement::hasObjectViewBoxChanged().
                protect(video->videoElement())->hasObjectViewBoxChanged(!newStyle->objectViewBox().isNone());
#endif
            }
        }
#endif

        if (is<RenderWidget>(*replaced) && replaced->embeddedSVGRoot() && (oldStyle->objectFit() != newStyle->objectFit() || oldStyle->objectPosition() != newStyle->objectPosition() || objectViewBoxChanged))
            replaced->setNeedsLayout();
    };
    invalidateReplacedContent();

    auto forceRelayoutChildrenIfNeeded = [&] {
        // It's possible for our border/padding to change, but for the overall logical width of the block to
        // end up being the same. We keep track of this change so in layoutBlock, we can know to set relayoutChildren=true.
        if (!block || m_diff != Style::DifferenceResult::Layout || !block->needsLayout())
            return;
        // Out-of-flow boxes anchored to the padding box.
        if (block->contentBoxLogicalWidthChanged(*oldStyle, newStyle) || (block->outOfFlowBoxes() && block->paddingBoxLogicalHeightChanged(*oldStyle, newStyle)))
            block->setShouldForceRelayoutChildren(true);
    };
    forceRelayoutChildrenIfNeeded();

    auto invalidateFloatsIfFloatPropagationWasLost = [&] {
        if (!blockFlow || m_diff != Style::DifferenceResult::Layout)
            return;
        // After our style changed, if we lose our ability to propagate floats into next sibling
        // blocks, then we need to find the top most parent containing that overhanging float and
        // then mark its descendants with floats for layout and clear all floats from its next
        // sibling blocks that exist in our float list. See bug 56299 and 62875.
        bool couldPropagateFloatIntoSibling = oldStyle->floating() == Float::None && !oldStyle->hasOutOfFlowPosition() && !RenderBox::avoidsFloats(*blockFlow, *oldStyle);
        bool canPropagateFloatIntoSibling = !blockFlow->isFloatingOrOutOfFlowPositioned() && !blockFlow->avoidsFloats();
        if (!couldPropagateFloatIntoSibling || canPropagateFloatIntoSibling || !blockFlow->hasOverhangingFloats())
            return;
        CheckedPtr<RenderBlockFlow> parentBlock = blockFlow;
        for (CheckedRef ancestor : ancestorsOfType<RenderBlockFlow>(*blockFlow)) {
            if (ancestor->isRenderView())
                break;
            if (ancestor->hasOverhangingFloats()) {
                for (auto& floatItem : blockFlow->placedFloats().list()) {
                    CheckedRef floatBox = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());
                    if (ancestor->hasOverhangingFloat(floatBox)) {
                        parentBlock = ancestor.ptr();
                        break;
                    }
                }
            }
        }

        parentBlock->markAllDescendantsWithFloatsForLayout();
        parentBlock->markSiblingsWithFloatsForLayout();
    };
    invalidateFloatsIfFloatPropagationWasLost();

    auto invalidateInlineChildrenContentWidths = [&] {
        if (!blockFlow || m_diff != Style::DifferenceResult::Layout || !blockFlow->selfNeedsLayout() || !blockFlow->childrenInline())
            return;
        for (auto walker = InlineWalker(*blockFlow); !walker.atEnd(); walker.advance())
            protect(walker.current())->invalidateContentLogicalWidths();
    };
    invalidateInlineChildrenContentWidths();

    auto invalidateFlexItems = [&] {
        CheckedPtr flexContainer = dynamicDowncast<RenderFlexibleBox>(*box);
        if (!flexContainer || is<RenderMenuList>(*flexContainer) || m_diff != Style::DifferenceResult::Layout)
            return;
        auto oldAlignItems = oldStyle->alignItems().resolve().position();
        auto newAlignItems = newStyle->alignItems().resolve().position();
        auto alignItemsStretchChanged = (oldAlignItems == ItemPosition::Normal || oldAlignItems == ItemPosition::Stretch) != (newAlignItems == ItemPosition::Normal || newAlignItems == ItemPosition::Stretch);
        for (CheckedRef flexItem : childrenOfType<RenderBox>(*flexContainer)) {
            // Flex items that were previously stretching need to be relayed out so we
            // can compute new available cross axis space. This is only necessary for
            // stretching since other alignment values don't change the size of the
            // box.
            if (alignItemsStretchChanged && flexItem->style().alignSelf().isAuto())
                flexItem->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        }
    };
    invalidateFlexItems();

    auto clearLegacyLineClamp = [&] {
        // The line clamp only applies to vertical boxes, see RenderDeprecatedFlexibleBox::layoutVerticalBox().
        CheckedPtr deprecatedFlexibleBox = dynamicDowncast<RenderDeprecatedFlexibleBox>(*box);
        if (!deprecatedFlexibleBox || !oldStyle->hasLegacyLineClamp() || oldStyle->boxOrient() == BoxOrient::Horizontal)
            return;
        if (newStyle->hasLegacyLineClamp() && newStyle->boxOrient() != BoxOrient::Horizontal)
            return;
        deprecatedFlexibleBox->clearLineClamp();
    };
    clearLegacyLineClamp();

    auto invalidateGridItems = [&] {
        CheckedPtr grid = dynamicDowncast<RenderGrid>(*box);
        if (!grid || m_diff != Style::DifferenceResult::Layout)
            return;

        grid->clearIntrinsicLogicalHeightsForRowSizingFirstPass();

        auto hasDifferentTrackSizes = [&newStyle, &oldStyle](Style::GridTrackSizingDirection direction) {
            return newStyle->gridTemplateList(direction).sizes != oldStyle->gridTemplateList(direction).sizes;
        };

        if (oldStyle->writingMode().isOrthogonal(newStyle->writingMode())) {
            for (CheckedRef gridItem : childrenOfType<RenderGrid>(*grid)) {
                if (gridItem->isSubgrid())
                    gridItem->setNeedsItemPlacement();
            }
        }

        if (hasDifferentTrackSizes(Style::GridTrackSizingDirection::Columns) || hasDifferentTrackSizes(Style::GridTrackSizingDirection::Rows)) {
            for (CheckedRef gridItem : childrenOfType<RenderBox>(*grid))
                gridItem->setChildNeedsLayout();
        }

        bool alignItemsStretchChanged = [&] {
            auto oldAlignItems = oldStyle->alignItems().resolve().position();
            auto newAlignItems = newStyle->alignItems().resolve().position();
            return oldAlignItems != newAlignItems && (oldAlignItems == ItemPosition::Normal || newAlignItems == ItemPosition::Normal || oldAlignItems == ItemPosition::Stretch || newAlignItems == ItemPosition::Stretch);
        }();
        bool justifyItemsStretchChanged = [&] {
            auto oldJustifyItems = oldStyle->justifyItems().resolve().position();
            auto newJustifyItems = newStyle->justifyItems().resolve().position();
            return oldJustifyItems != newJustifyItems && (oldJustifyItems == ItemPosition::Normal || newJustifyItems == ItemPosition::Normal || oldJustifyItems == ItemPosition::Stretch || newJustifyItems == ItemPosition::Stretch);
        }();
        if (alignItemsStretchChanged || justifyItemsStretchChanged) {
            // Style changes on the grid container implying stretching (to-stretch) or
            // shrinking (from-stretch) require the affected items to be laid out again.
            // These logic only applies to 'stretch' since the rest of the alignment
            // values don't change the size of the box.
            // In any case, the items' overrideSize will be cleared and recomputed (if
            // necessary)  as part of the Grid layout logic, triggered by this style
            // change.
            for (CheckedRef gridItem : childrenOfType<RenderBox>(*grid)) {
                if (gridItem->isOutOfFlowPositioned())
                    continue;

                if (grid->selfAlignmentChangedToStretch(LogicalBoxAxis::Block, *oldStyle, newStyle, gridItem)
                    || grid->selfAlignmentChangedFromStretch(LogicalBoxAxis::Block, *oldStyle, newStyle, gridItem)
                    || grid->selfAlignmentChangedToStretch(LogicalBoxAxis::Inline, *oldStyle, newStyle, gridItem)
                    || grid->selfAlignmentChangedFromStretch(LogicalBoxAxis::Inline, *oldStyle, newStyle, gridItem)) {
                    gridItem->setNeedsLayout();
                }
            }
        }

        auto subgridDidChange = grid->subgridDidChange(*oldStyle);
        auto isSubgridWithIndependentFormattingContextChange = [&] {
            if (newStyle->gridTemplateRows().subgrid || newStyle->gridTemplateColumns().subgrid)
                return RenderBlock::establishesIndependentFormattingContextIgnoringDisplayType(*grid, *oldStyle) != RenderBlock::establishesIndependentFormattingContextIgnoringDisplayType(*grid, newStyle);
            return false;
        };
        if (grid->explicitGridDidResize(*oldStyle)
            || grid->namedGridLinesDefinitionDidChange(*oldStyle)
            || grid->implicitGridLinesDefinitionDidChange(*oldStyle)
            || oldStyle->gridAutoFlow() != newStyle->gridAutoFlow()
            || newStyle->gridTemplateColumns().autoRepeatSizes.size()
            || newStyle->gridTemplateRows().autoRepeatSizes.size()
            || subgridDidChange == SubgridDidChange::Yes
            || isSubgridWithIndependentFormattingContextChange())
            grid->setNeedsItemPlacement(subgridDidChange);
    };
    invalidateGridItems();

    auto invalidateTableCollapsedBorders = [&] {
        CheckedPtr cell = dynamicDowncast<RenderTableCell>(*box);
        CheckedPtr<RenderTable> table;
        if (CheckedPtr tableBox = dynamicDowncast<RenderTable>(*box))
            table = tableBox;
        else if (CheckedPtr section = dynamicDowncast<RenderTableSection>(*box))
            table = section->table();
        else if (CheckedPtr row = dynamicDowncast<RenderTableRow>(*box))
            table = row->table();
        else if (CheckedPtr column = dynamicDowncast<RenderTableCol>(*box))
            table = column->table();
        else if (cell)
            table = cell->table();
        if (table)
            table->invalidateCollapsedBordersAfterStyleChangeIfNeeded(*oldStyle, newStyle, cell.get());
    };
    invalidateTableCollapsedBorders();

    auto invalidateTableRow = [&] {
        CheckedPtr row = dynamicDowncast<RenderTableRow>(*box);
        if (!row)
            return;
        ASSERT(newStyle->display() == Style::DisplayType::TableRow);
        if (newStyle->logicalHeight() != oldStyle->logicalHeight()) {
            if (CheckedPtr section = row->section())
                section->rowLogicalHeightChanged(row->rowIndex());
        }

        // If border was changed, notify table.
        if (CheckedPtr table = row->table()) {
            if (m_diff == Style::DifferenceResult::Layout && row->needsLayout() && table->collapseBorders() && borderWidthChanged(oldStyle, newStyle.ptr())) {
                // If the border width changes on a row, we need to make sure the cells in the row know to lay out again.
                // This only happens when borders are collapsed, since they end up affecting the border sides of the cell
                // itself.
                auto propagateNeedsLayoutOnBorderSizeChange = [&](RenderTableRow& tableRow) {
                    for (CheckedPtr cell = tableRow.firstCell(); cell; cell = cell->nextCell())
                        cell->setNeedsLayoutAndInvalidateContentLogicalWidths();
                };
                propagateNeedsLayoutOnBorderSizeChange(*row);
                if (CheckedPtr previousRow = row->previousRow())
                    propagateNeedsLayoutOnBorderSizeChange(*previousRow);
                if (CheckedPtr nextRow = row->nextRow())
                    propagateNeedsLayoutOnBorderSizeChange(*nextRow);
            }
        }
    };
    invalidateTableRow();

    auto invalidateTableColumn = [&] {
        CheckedPtr column = dynamicDowncast<RenderTableCol>(*box);
        if (!column)
            return;
        CheckedPtr table = column->table();
        if (!table || oldStyle->width() == newStyle->width())
            return;
        table->recalcSectionsIfNeeded();
        for (CheckedRef section : childrenOfType<RenderTableSection>(*table)) {
            unsigned nEffCols = table->numEffCols();
            for (unsigned j = 0; j < nEffCols; j++) {
                unsigned rowCount = section->numRows();
                for (unsigned i = 0; i < rowCount; i++) {
                    CheckedPtr cell = section->primaryCellAt(i, j);
                    if (!cell)
                        continue;
                    cell->invalidateContentLogicalWidths();
                }
            }
        }
    };
    invalidateTableColumn();

    auto invalidateTableCell = [&] {
        CheckedPtr cell = dynamicDowncast<RenderTableCell>(*box);
        if (!cell)
            return;
        ASSERT(newStyle->display() == Style::DisplayType::TableCell);
        ASSERT(!cell->row() || cell->row()->rowIndexWasSet());
        if (cell->parent() && cell->section()) {
            auto rowWritingMode = cell->row()->writingMode();
            if (newStyle->logicalHeight(rowWritingMode) != oldStyle->logicalHeight(rowWritingMode))
                protect(cell->section())->rowLogicalHeightChanged(cell->rowIndex());
        }

        // Our intrinsic padding pushes us down to align with the baseline of other cells on the row. If our vertical-align
        // has changed then so will the padding needed to align with other cells - clear it so we can recalculate it from scratch.
        if (newStyle->verticalAlign() != oldStyle->verticalAlign() || newStyle->alignContent() != oldStyle->alignContent())
            cell->clearIntrinsicPadding();

        CheckedPtr table = cell->table();
        if (!table || !table->collapseBorders() || m_diff != Style::DifferenceResult::Layout)
            return;
        markCellDirtyWhenCollapsedBorderChanges(protect(table->cellBelow(cell.get())));
        markCellDirtyWhenCollapsedBorderChanges(protect(table->cellAbove(cell.get())));
        markCellDirtyWhenCollapsedBorderChanges(protect(table->cellBefore(cell.get())));
        markCellDirtyWhenCollapsedBorderChanges(protect(table->cellAfter(cell.get())));
    };
    invalidateTableCell();

    auto invalidateListItem = [&] {
        CheckedPtr listItem = dynamicDowncast<RenderListItem>(*box);
        if (!listItem || m_diff != Style::DifferenceResult::Layout)
            return;
        if (oldStyle->usedCounterDirectives().map.get("list-item"_s) != newStyle->usedCounterDirectives().map.get("list-item"_s))
            listItem->usedCounterDirectivesChanged();
        if (listItem->outsideMarkerPosition())
            listItem->invalidateOutsideMarkerContainer();
    };
    invalidateListItem();

    if (CheckedPtr fragmentedFlow = dynamicDowncast<RenderFragmentedFlow>(*box); fragmentedFlow && oldStyle->writingMode().computedWritingMode() != fragmentedFlow->writingMode().computedWritingMode())
        fragmentedFlow->invalidateFragments();

#if ENABLE(MATHML)
    // MathML displaystyle changes can affect layout.
    if (is<RenderMathMLBlock>(*box) && newStyle->mathStyle() != oldStyle->mathStyle())
        box->setNeedsLayoutAndInvalidateContentLogicalWidths();
#endif
}

void StyleChangeInvalidation::updateRegistrations(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();
    CheckedRef renderView = renderer->view();

    auto updateContentVisibilityDocumentState = [&] {
        RefPtr element = renderer->element();
        if (!element)
            return;
        bool contentVisibilityChanged = oldStyle && oldStyle->contentVisibility() != newStyle->contentVisibility();
        if (contentVisibilityChanged) {
            if (oldStyle->contentVisibility() == ContentVisibility::Auto)
                ContentVisibilityDocumentState::unobserve(*element);
            auto wasSkippedContent = oldStyle->contentVisibility() == ContentVisibility::Hidden ? IsSkippedContent::Yes : IsSkippedContent::No;
            auto isSkippedContent = newStyle->contentVisibility() == ContentVisibility::Hidden ? IsSkippedContent::Yes : IsSkippedContent::No;
            ContentVisibilityDocumentState::updateAnimations(*element, wasSkippedContent, isSkippedContent);
        }
        if ((contentVisibilityChanged || !oldStyle) && newStyle->contentVisibility() == ContentVisibility::Auto)
            ContentVisibilityDocumentState::observe(*element);
    };
    updateContentVisibilityDocumentState();

    auto updateRenderViewCounts = [&] {
        bool hadOutline = oldStyle && oldStyle->hasOutline();
        bool hasOutline = newStyle->hasOutline();
        if (hadOutline != hasOutline) {
            if (hasOutline)
                renderView->incrementRendersWithOutline();
            else
                renderView->decrementRendersWithOutline();
        }

        bool hadNamedPage = oldStyle && oldStyle->pageName().isCustomIdent();
        bool hasNamedPage = newStyle->pageName().isCustomIdent();
        if (hadNamedPage != hasNamedPage) {
            if (hasNamedPage)
                renderView->frameView().layoutContext().incrementRenderersWithNamedPage();
            else
                renderView->frameView().layoutContext().decrementRenderersWithNamedPage();
        }

        bool hadPixelMovingFilter = oldStyle && oldStyle->filter().hasFilterThatMovesPixels();
        bool hasPixelMovingFilter = newStyle->filter().hasFilterThatMovesPixels();
        if (hadPixelMovingFilter != hasPixelMovingFilter) {
            if (hasPixelMovingFilter)
                renderView->incrementRenderersWithPixelMovingFilter();
            else
                renderView->decrementRenderersWithPixelMovingFilter();
        }
    };
    updateRenderViewCounts();

    auto updateSlowRepaintObjectRegistration = [&] {
        bool newStyleSlowScroll = false;
        if (Style::hasImageWithAttachment(newStyle->backgroundLayers(), FillAttachment::FixedBackground) && !renderer->pageSettings().fixedBackgroundsPaintRelativeToDocument) {
            newStyleSlowScroll = true;
            auto rootElementRendererHasBackground = [&] {
                CheckedPtr rootElementRenderer = renderer->document().documentElement()->renderer();
                return rootElementRenderer && rootElementRenderer->hasBackground();
            };
            bool drawsRootBackground = renderer->isDocumentElementRenderer() || (renderer->isBody() && !rootElementRendererHasBackground());
            if (drawsRootBackground && Style::hasEntirelyFixedBackground(newStyle->backgroundLayers()) && renderView->compositor().supportsFixedRootBackgroundCompositing())
                newStyleSlowScroll = false;
        }

        Ref frameView = renderView->frameView();
        if (frameView->hasSlowRepaintObject(renderer)) {
            if (!newStyleSlowScroll)
                frameView->removeSlowRepaintObject(renderer);
        } else if (newStyleSlowScroll)
            frameView->addSlowRepaintObject(renderer);
    };
    updateSlowRepaintObjectRegistration();

    auto updateViewportConstrainedObjectRegistration = [&] {
        CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(renderer);
        if (!layerModelObject)
            return;
        bool newStyleIsViewportConstrained = newStyle->hasViewportConstrainedPosition();
        bool oldStyleIsViewportConstrained = oldStyle && oldStyle->hasViewportConstrainedPosition();
        if (newStyleIsViewportConstrained == oldStyleIsViewportConstrained)
            return;
        if (newStyleIsViewportConstrained && layerModelObject->layer())
            protect(renderView->frameView())->addViewportConstrainedObject(*layerModelObject);
        else
            protect(renderView->frameView())->removeViewportConstrainedObject(*layerModelObject);
    };
    updateViewportConstrainedObjectRegistration();

    auto updateAnchorRegistration = [&] {
        CheckedPtr boxModelObject = dynamicDowncast<RenderBoxModelObject>(renderer);
        if (!boxModelObject)
            return;
        if (Style::AnchorPositionEvaluator::isAnchor(newStyle))
            renderView->registerAnchor(*boxModelObject);
        else if (oldStyle && Style::AnchorPositionEvaluator::isAnchor(*oldStyle))
            renderView->unregisterAnchor(*boxModelObject);
    };
    updateAnchorRegistration();

    auto updateBoxRegistrations = [&] {
        CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
        if (!box)
            return;

        bool boxContributesSnapPositions = !newStyle->scrollSnapAlign().isNone();
        if (boxContributesSnapPositions || (oldStyle && !oldStyle->scrollSnapAlign().isNone())) {
            if (boxContributesSnapPositions)
                renderView->registerBoxWithScrollSnapPositions(*box);
            else
                renderView->unregisterBoxWithScrollSnapPositions(*box);
        }

        if (newStyle->containerType().hasSizeContainment())
            renderView->registerContainerQueryBox(*box);
        else if (oldStyle && oldStyle->containerType().hasSizeContainment())
            renderView->unregisterContainerQueryBox(*box);

        // A pseudo-element is never selected as a query container, so there is nothing to track for it.
        if (newStyle->containerType().hasScrollState() && box->nonPseudoElement())
            renderView->registerScrollStateQueryBox(*box);
        else if (oldStyle && oldStyle->containerType().hasScrollState())
            renderView->unregisterScrollStateQueryBox(*box);

        if (!newStyle->positionTryFallbacks().isNone() && newStyle->hasOutOfFlowPosition())
            renderView->registerPositionTryBox(*box);
        else if (oldStyle && !oldStyle->positionTryFallbacks().isNone() && oldStyle->hasOutOfFlowPosition())
            renderView->unregisterPositionTryBox(*box);
    };
    updateBoxRegistrations();

    auto updateAnchorPositionedRegistrations = [&] {
        CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
        if (!box || !oldStyle)
            return;
        bool wasAnchorPositioned = Style::AnchorPositionEvaluator::isAnchorPositioned(*oldStyle);
        bool isAnchorPositioned = Style::AnchorPositionEvaluator::isAnchorPositioned(newStyle);
        if (wasAnchorPositioned != isAnchorPositioned)
            renderView->frameView().clearCachedHasAnchorPositionedViewportConstrainedObjects();

        CheckedRef layoutContext = box->layoutContext();
        if (wasAnchorPositioned && !isAnchorPositioned) {
            // Only out-of-flow code manages these, so if we're changing we need to clear them.
            // Keep this in sync with RenderBox::willBeDestroyed().
            layoutContext->unregisterAnchorScrollAdjusterFor(*box);
        }
        if ((box->layer() && m_diff == Style::DifferenceResult::Layout && box->hasNonVisibleOverflow()) || oldStyle->isOverflowVisible() != newStyle->isOverflowVisible())
            layoutContext->invalidateAnchorDependenciesForScroller(*box);
    };
    updateAnchorPositionedRegistrations();
}

void StyleChangeInvalidation::invalidateSVGResources(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();

    auto updateLegacySVGResourcesCache = [&] {
        if (renderer->pageSettings().layerBasedSVGEngineEnabled)
            return;
        if (!is<LegacyRenderSVGModelObject>(renderer) && !is<LegacyRenderSVGRoot>(renderer) && !is<RenderSVGBlock>(renderer) && !(is<RenderSVGInline>(renderer) && !renderer->isAnonymous()))
            return;
        SVGResourcesCache::clientStyleChanged(renderer, m_diff, oldStyle, newStyle);
        if (CheckedPtr path = dynamicDowncast<LegacyRenderSVGPath>(renderer); path && !path->shouldGenerateMarkerPositions())
            path->clearMarkerPositions();
    };
    updateLegacySVGResourcesCache();

    auto invalidateGradient = [&] {
        CheckedPtr stop = dynamicDowncast<RenderSVGGradientStop>(renderer);
        if (!stop || m_diff == Style::DifferenceResult::Equal)
            return;
        // <stop> elements should only be allowed to make renderers under gradient elements
        // but I can imagine a few cases we might not be catching, so let's not crash if our parent isn't a gradient.
        RefPtr gradient = stop->gradientElement();
        CheckedPtr gradientRenderer = gradient ? gradient->renderer() : nullptr;
        if (!gradientRenderer)
            return;
        if (CheckedPtr resourceGradient = dynamicDowncast<RenderSVGResourceGradient>(*gradientRenderer)) {
            resourceGradient->invalidateGradient();
            return;
        }
        downcast<LegacyRenderSVGResourceContainer>(*gradientRenderer).removeAllClientsFromCacheAndMarkForInvalidation();
    };
    invalidateGradient();

    SVGRenderSupport::styleChanged(renderer, oldStyle);

    auto updateReferencedSVGResources = [&] {
        if (m_diff < Style::DifferenceResult::Repaint)
            return;
        renderer->updateReferencedSVGResources();
        if (oldStyle && m_diff <= Style::DifferenceResult::RepaintLayer)
            renderer->repaintClientsOfReferencedSVGResources();
    };
    updateReferencedSVGResources();

    auto invalidatePaintServerCache = [&] {
        CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(renderer);
        if (!layerModelObject)
            return;
        // Drop the cached paint-server resolution only when fill/stroke actually changed. SVG animation
        // restyles the element every frame (e.g. the transform presentation attribute) without touching
        // fill/stroke, and the cache must survive those to be worthwhile.
        if (oldStyle && oldStyle->fill() == newStyle->fill() && oldStyle->stroke() == newStyle->stroke())
            return;
        layerModelObject->invalidateSVGPaintServerCache();
    };
    invalidatePaintServerCache();
}

void StyleChangeInvalidation::updateScrollbars(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(m_renderer);
    if (!layerModelObject || !oldStyle)
        return;
    CheckedRef newStyle = layerModelObject->style();
    bool isDocumentElementRenderer = layerModelObject->isDocumentElementRenderer();

    auto updateScrollbarSteps = [&] {
        if (oldStyle->scrollPaddingEqual(newStyle))
            return;
        if (isDocumentElementRenderer)
            protect(layerModelObject->view().frameView())->updateScrollbarSteps();
        else if (CheckedPtr layer = layerModelObject->layer())
            layer->updateScrollbarSteps();
    };
    updateScrollbarSteps();

    auto updateListBoxScrollbarOrientation = [&] {
        CheckedPtr listBox = dynamicDowncast<RenderListBox>(*layerModelObject);
        if (!listBox || !listBox->hasScrollbar() || oldStyle->writingMode() == newStyle->writingMode())
            return;
        listBox->setHasScrollbar(listBox->scrollbarOrientationForWritingMode());
    };
    updateListBoxScrollbarOrientation();

    auto invalidateScrollbarPart = [&] {
        CheckedPtr scrollbarPart = dynamicDowncast<RenderScrollbarPart>(*layerModelObject);
        if (!scrollbarPart || scrollbarPart->part() == NoPart || m_diff < Style::DifferenceResult::Repaint)
            return;
        if (RefPtr scrollbar = scrollbarPart->scrollbar())
            scrollbar->theme().invalidatePart(*scrollbar, scrollbarPart->part());
    };
    invalidateScrollbarPart();

    CheckedPtr box = dynamicDowncast<RenderBox>(*layerModelObject);
    CheckedPtr layer = layerModelObject->layer();
    if (!box || !layer)
        return;

    auto adjustScrollPositionForZoomChange = [&] {
        // If our zoom factor changes and we have a defined scrollLeft/Top, we need to adjust that value into the
        // new zoomed coordinate space.
        if (!box->hasNonVisibleOverflow() || oldStyle->usedZoom() == newStyle->usedZoom())
            return;
        if (CheckedPtr scrollableArea = layer->scrollableArea()) {
            ScrollPosition scrollPosition = scrollableArea->scrollPosition();
            float zoomScaleFactor = newStyle->usedZoom() / oldStyle->usedZoom();
            scrollPosition.scale(zoomScaleFactor);
            scrollableArea->setPostLayoutScrollPosition(scrollPosition);
        }
    };
    adjustScrollPositionForZoomChange();

    auto updateScrollbarSide = [&] {
        if (oldStyle->shouldPlaceVerticalScrollbarOnLeft() == newStyle->shouldPlaceVerticalScrollbarOnLeft())
            return;
        if (CheckedPtr scrollableArea = layer->scrollableArea())
            scrollableArea->scrollbarsController().scrollbarLayoutDirectionChanged(box->shouldPlaceVerticalScrollbarOnLeft() ? UserInterfaceLayoutDirection::RTL : UserInterfaceLayoutDirection::LTR);
    };
    updateScrollbarSide();

    auto updateScrollbarWidth = [&] {
        if (oldStyle->scrollbarWidth() == newStyle->scrollbarWidth())
            return;
        if (isDocumentElementRenderer)
            protect(box->view().frameView())->scrollbarWidthChanged(Style::toPlatform(newStyle->scrollbarWidth()));
        else if (CheckedPtr scrollableArea = layer->scrollableArea())
            scrollableArea->scrollbarWidthChanged(Style::toPlatform(newStyle->scrollbarWidth()));
    };
    updateScrollbarWidth();

    auto updateScrollbarColor = [&] {
        if (oldStyle->scrollbarColor() == newStyle->scrollbarColor())
            return;
        std::optional<ScrollbarColor> scrollbarColor;
        if (auto value = newStyle->scrollbarColor().tryValue()) {
            Style::ColorResolver colorResolver { newStyle.get() };
            scrollbarColor = ScrollbarColor {
                .thumbColor = colorResolver.colorResolvingCurrentColorApplyingColorFilter(value->thumb),
                .trackColor = colorResolver.colorResolvingCurrentColorApplyingColorFilter(value->track)
            };
        }
        if (isDocumentElementRenderer)
            protect(box->view().frameView())->scrollbarColorDidChange(scrollbarColor);
        else if (CheckedPtr scrollableArea = layer->scrollableArea())
            scrollableArea->scrollbarColorDidChange(scrollbarColor);
    };
    updateScrollbarColor();

#if ENABLE(DARK_MODE_CSS)
    auto invalidateScrollbarsForColorSchemeChange = [&] {
        if (oldStyle->colorScheme() == newStyle->colorScheme())
            return;
        if (isDocumentElementRenderer)
            protect(box->view().frameView())->invalidateScrollbars();
        else if (CheckedPtr scrollableArea = layer->scrollableArea())
            scrollableArea->invalidateScrollbars();
    };
    invalidateScrollbarsForColorSchemeChange();
#endif
}

void StyleChangeInvalidation::notifyViewOfRootOrBodyStyleChange(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    if (!renderer->isDocumentElementRenderer() && !renderer->isBody())
        return;
    CheckedRef view = renderer->view();
    Ref frameView = view->frameView();
    frameView->updateExtendBackgroundIfNecessary();

    if (!is<RenderBox>(renderer))
        return;
    frameView->recalculateScrollbarOverlayStyle();
    if (m_diff != Style::DifferenceResult::Equal)
        protect(view->compositor())->rootOrBodyStyleChanged(downcast<RenderBox>(renderer), oldStyle);
}

void StyleChangeInvalidation::updateWidget(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr widgetRenderer = dynamicDowncast<RenderWidget>(m_renderer);
    if (!widgetRenderer)
        return;
    CheckedRef newStyle = widgetRenderer->style();
    RefPtr widget = widgetRenderer->widget();

    auto updateWidgetVisibility = [&] {
        if (!widget)
            return;
        if (widgetRenderer->usedStyle().visibility() != UsedVisibility::Visible)
            widget->hide();
        else
            widget->show();

        if (CheckedPtr cache = widgetRenderer->document().existingAXObjectCache())
            cache->onWidgetVisibilityChanged(*widgetRenderer);
    };
    updateWidgetVisibility();

    if (!oldStyle)
        return;
    RefPtr frameView = dynamicDowncast<LocalFrameView>(widget);
    if (!frameView)
        return;

    // If this is an iframe and its zoom or an ancestor's changed, the content's root zoom changes.
    if (oldStyle->usedZoom() != newStyle->usedZoom())
        protect(frameView->frame())->frameOwnerZoomDidChange();

    // This is a subset of RenderElement::visibleToHitTesting(), only considering styles. Keep in sync.
    auto isStyleVisibleToHitTesting = [](const Style::ComputedStyle& style) {
        return style.visibility() == Visibility::Visible && !style.isForceHidden() && style.usedPointerEvents() != PointerEvents::None;
    };

    // If this is a frame and its own or an ancestor's visibility to hit testing changes, the
    // iframe needs to check if it becomes scrollable.
    if (isStyleVisibleToHitTesting(*oldStyle) != isStyleVisibleToHitTesting(newStyle))
        frameView->frameOwnerVisibleToHitTestingDidChange();

    if ((!widgetRenderer->isRenderFrame() && !widgetRenderer->isRenderIFrame()) || m_diff < Style::DifferenceResult::Repaint)
        return;
    RefPtr document = widgetRenderer->document();
    if (document->useDarkAppearance(oldStyle) != document->useDarkAppearance(newStyle.ptr())) {
        frameView->invalidateForFrameOwnerColorSchemeChange();
        protect(frameView->layoutContext())->scheduleLayout();
    }
}

void StyleChangeInvalidation::notifyElement(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();

#if ENABLE(VIDEO)
    auto notifyMediaElement = [&] {
        CheckedPtr media = dynamicDowncast<RenderMedia>(renderer);
        if (!media)
            return;
        Ref mediaElement = media->mediaElement();
        if (!oldStyle || newStyle->visibility() != oldStyle->visibility() || newStyle->isForceHidden() != oldStyle->isForceHidden())
            mediaElement->visibilityDidChange();
        if (!oldStyle || newStyle->dynamicRangeLimit() != oldStyle->dynamicRangeLimit())
            mediaElement->dynamicRangeLimitDidChange(newStyle->dynamicRangeLimit().toPlatformDynamicRangeLimit());
        if (oldStyle && newStyle->transform() != oldStyle->transform())
            mediaElement->layoutSizeChanged();
    };
    notifyMediaElement();
#endif

#if ENABLE(MODEL_ELEMENT) && HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    auto notifyModelElement = [&] {
        CheckedPtr model = dynamicDowncast<RenderModel>(renderer);
        if (!model || (oldStyle && newStyle->dynamicRangeLimit() == oldStyle->dynamicRangeLimit()))
            return;
        protect(model->modelElement())->dynamicRangeLimitDidChange(newStyle->dynamicRangeLimit().toPlatformDynamicRangeLimit());
    };
    notifyModelElement();
#endif

    auto notifySVGPathElement = [&] {
        if (!is<RenderSVGPath>(renderer) && !is<LegacyRenderSVGPath>(renderer))
            return;
        if (oldStyle && newStyle->d() == oldStyle->d())
            return;
        if (RefPtr pathElement = dynamicDowncast<SVGPathElement>(renderer->element()))
            pathElement->pathDidChange();
    };
    notifySVGPathElement();

    auto notifyFilterPrimitiveElement = [&] {
        if (m_diff == Style::DifferenceResult::Equal || !oldStyle)
            return;
        RefPtr<SVGFilterPrimitiveStandardAttributes> filterPrimitiveElement;
        if (CheckedPtr filterPrimitive = dynamicDowncast<RenderSVGResourceFilterPrimitive>(renderer))
            filterPrimitiveElement = &filterPrimitive->filterPrimitiveElement();
        else if (CheckedPtr legacyFilterPrimitive = dynamicDowncast<LegacyRenderSVGResourceFilterPrimitive>(renderer))
            filterPrimitiveElement = &legacyFilterPrimitive->filterPrimitiveElement();
        if (!filterPrimitiveElement)
            return;
        if (isAnyOf<SVGFEFloodElement, SVGFEDropShadowElement>(*filterPrimitiveElement)) {
            if (newStyle->floodColor() != oldStyle->floodColor())
                filterPrimitiveElement->primitiveAttributeChanged(SVGNames::flood_colorAttr);
            if (newStyle->floodOpacity() != oldStyle->floodOpacity())
                filterPrimitiveElement->primitiveAttributeChanged(SVGNames::flood_opacityAttr);
        } else if (isAnyOf<SVGFEDiffuseLightingElement, SVGFESpecularLightingElement>(*filterPrimitiveElement)) {
            if (newStyle->lightingColor() != oldStyle->lightingColor())
                filterPrimitiveElement->primitiveAttributeChanged(SVGNames::lighting_colorAttr);
        }
    };
    notifyFilterPrimitiveElement();

    auto updatePlaceholderVisibility = [&] {
        CheckedPtr textControl = dynamicDowncast<RenderTextControl>(renderer);
        if (!textControl)
            return;
        Ref formControlElement = textControl->textFormControlElement();
        if (!formControlElement->innerTextElement())
            return;
        formControlElement->updatePlaceholderVisibility();
    };
    updatePlaceholderVisibility();
}

void StyleChangeInvalidation::invalidateQuotesAndCounters(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    RefPtr element = renderer->element();
    if (!oldStyle || !element || !renderer->parent())
        return;
    // When effective style containment changes, quote and counter scoping
    // boundaries change, so all quotes and the counter tree need to be recalculated.
    if (Style::ContainmentChecker { *oldStyle, *element }.shouldApplyStyleContainment() == renderer->shouldApplyStyleContainment())
        return;
    CheckedRef view = renderer->view();
    view->setHasQuotesNeedingUpdate(true);
    view->setHasCounterTreeNeedingUpdate(true);
}

void StyleChangeInvalidation::invalidateScrollAnchoring(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    if (!renderer->parent() || !renderer->pageSettings().cssScrollAnchoringEnabled)
        return;

    auto isLayoutDiff = [](Style::Difference diff) {
        switch (diff.result) {
        case Style::DifferenceResult::Equal:
        case Style::DifferenceResult::Repaint:
        case Style::DifferenceResult::RepaintIfText:
        case Style::DifferenceResult::RepaintLayer:
        case Style::DifferenceResult::NewStyle:
            return false;
        case Style::DifferenceResult::Overflow:
        case Style::DifferenceResult::RecompositeLayer:
            return diff.contextSensitiveProperties.contains(Style::DifferenceContextSensitiveProperty::Transform);
        case Style::DifferenceResult::LayoutOutOfFlowMovementOnly:
        case Style::DifferenceResult::OverflowAndOutOfFlowMovement:
        case Style::DifferenceResult::Layout:
            return true;
        }
        return false;
    };
    CheckedRef newStyle = renderer->style();
    if (!isLayoutDiff(m_diff) || !newStyle->scrollAnchoringSuppressionStyleDidChange(oldStyle))
        return;

    auto findNearestScrollAnchoringController = [](const RenderElement& renderer) -> CheckedPtr<ScrollAnchoringController> {
        // At this point we can't find the appropriate enclosing ScrollAnchoringController, because we haven't done layout.
        // We will, however, have created a ScrollAnchoringController for potentially scrollable ancestors, so store
        // the bit there. It will be propagated later. FIXME: Propagation not implemented yet.
        // Note that this doesn't do a containing block walk; the spec talks about "element within the scrollable element".
        for (CheckedPtr ancestor = renderer.parent(); ancestor; ancestor = ancestor->parent()) {
            if (ancestor->hasLayer()) {
                if (CheckedPtr scrollableArea = downcast<RenderLayerModelObject>(*ancestor).layer()->scrollableArea()) {
                    if (CheckedPtr controller = scrollableArea->scrollAnchoringController())
                        return controller;
                }
            }
        }
        return protect(renderer.view().frameView())->scrollAnchoringController();
    };

    // https://drafts.csswg.org/css-scroll-anchoring/#suppression-triggers
    // Any change to the computed value of the position property...
    if (newStyle->outOfFlowPositionStyleDidChange(oldStyle)) {
        if (CheckedPtr controller = findNearestScrollAnchoringController(renderer))
            controller->notifyChildHadSuppressingStyleChange(renderer);
    }

    LOG_WITH_STREAM(ScrollAnchoring, stream << "StyleChangeInvalidation::invalidateScrollAnchoring: scroll anchoring suppression style change on " << renderer.get());
    renderer->setScrollAnchoringSuppressionStyleChanged(true);
}

void StyleChangeInvalidation::invalidateAncestorBackgroundObscuration()
{
    // Our opaqueness might have changed without triggering layout.
    if (m_diff < Style::DifferenceResult::Repaint || m_diff > Style::DifferenceResult::RepaintLayer)
        return;
    if (CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer))
        box->invalidateAncestorBackgroundObscurationStatus();
}

void StyleChangeInvalidation::notifyAccessibilityOfInertOrVisibilityChange(const Style::ComputedStyle* oldStyle)
{
    if (!oldStyle)
        return;
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();
    bool visibilityChanged = effectiveVisibilityOrZIndexChanged(*oldStyle, newStyle);
    bool inertChanged = oldStyle->effectiveInert() != newStyle->effectiveInert();
    if (!visibilityChanged && !inertChanged)
        return;
    if (CheckedPtr cache = renderer->document().existingAXObjectCache())
        cache->onInertOrVisibilityChange(renderer);
}

void StyleChangeInvalidation::notifyTextManipulationController()
{
    CheckedRef renderer = m_renderer;
    RefPtr element = renderer->element();
    if (!element || !element->shouldNotifyTextManipulationControllerIfDisplayed() || renderer->isSkippedContent())
        return;
    element->clearShouldNotifyTextManipulationControllerIfDisplayed();
    if (CheckedPtr textManipulationController = renderer->document().textManipulationControllerIfExists())
        textManipulationController->didAddOrCreateRendererForNode(*element);
}

void StyleChangeInvalidation::invalidateRenderingDependentRegions(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    auto regionsMayHaveChanged = [&] {
        if (oldStyle && effectiveVisibilityOrZIndexChanged(*oldStyle, protect(renderer->style())))
            return true;
#if ENABLE(IOS_TOUCH_EVENTS)
        // The layer may have moved.
        if (renderer->hasLayer() && (m_diff == Style::DifferenceResult::RecompositeLayer || m_diff >= Style::DifferenceResult::LayoutOutOfFlowMovementOnly))
            return true;
#endif
        return false;
    };
    if (regionsMayHaveChanged())
        protect(renderer->document())->invalidateRenderingDependentRegions();
}

#if !PLATFORM(IOS_FAMILY)
void StyleChangeInvalidation::scheduleCursorUpdate(const Style::ComputedStyle* oldStyle)
{
    CheckedRef renderer = m_renderer;
    if (!oldStyle || !renderer->parent() || oldStyle->cursor() == protect(renderer->style())->cursor())
        return;
    protect(renderer->frame().eventHandler())->scheduleCursorUpdate();
}
#endif

void StyleChangeInvalidation::updateImageClients(const Style::ComputedStyle* oldStyle)
{
    auto updateImagesInStyle = [&](const Style::ComputedStyle* style, const Style::ComputedStyle* oldStyle) {
        if (!style && !oldStyle)
            return;
        if ((style && Style::hasImageInAnyLayer(style->backgroundLayers())) || (oldStyle && Style::hasImageInAnyLayer(oldStyle->backgroundLayers())))
            updateFillImages(oldStyle ? &oldStyle->backgroundLayers() : nullptr, style ? &style->backgroundLayers() : nullptr);
        if ((style && Style::hasImageInAnyLayer(style->maskLayers())) || (oldStyle && Style::hasImageInAnyLayer(oldStyle->maskLayers())))
            updateFillImages(oldStyle ? &oldStyle->maskLayers() : nullptr, style ? &style->maskLayers() : nullptr);
        updateImage(oldStyle ? oldStyle->borderImageSource().tryStyleImage().get() : nullptr, style ? style->borderImageSource().tryStyleImage().get() : nullptr);
        updateImage(oldStyle ? oldStyle->maskBorderSource().tryStyleImage().get() : nullptr, style ? style->maskBorderSource().tryStyleImage().get() : nullptr);
        updateShapeImage(oldStyle ? &oldStyle->shapeOutside() : nullptr, style ? &style->shapeOutside() : nullptr);
    };

    CheckedRef newStyle = m_renderer->style();
    updateImagesInStyle(newStyle.ptr(), oldStyle);

    // Are there other pseudo-elements that need the resources to be registered?
    updateImagesInStyle(protect(newStyle->pseudoElementStyle({ PseudoElementType::FirstLine })), oldStyle ? protect(oldStyle->pseudoElementStyle({ PseudoElementType::FirstLine })) : nullptr);

    if (is<RenderListItem>(m_renderer))
        updateImage(oldStyle ? RenderListItem::outsideMarkerImage(*oldStyle).get() : nullptr, RenderListItem::outsideMarkerImage(newStyle).get());
}

template<typename FillLayers> void StyleChangeInvalidation::updateFillImages(const FillLayers* oldLayers, const FillLayers* newLayers)
{
    auto fillImagesAreIdentical = [](const FillLayers* layers1, const FillLayers* layers2) -> bool {
        if (layers1 == layers2)
            return true;
        if (!layers1 || !layers2)
            return false;
        if (layers1->usedLength() != layers2->usedLength())
            return false;

        for (auto [layer1, layer2] : zippedRange(layers1->usedValues(), layers2->usedValues())) {
            if (layer1.image() != layer2.image())
                return false;
            if (RefPtr image = layer1.image().tryStyleImage(); image && (image->errorOccurred() || !image->hasImage() || image->usesDataProtocol()))
                return false;
        }
        return true;
    };

    auto isRegisteredWithNewFillImages = [&] -> bool {
        if (!newLayers)
            return true;
        for (auto& layer : newLayers->usedValues()) {
            RefPtr image = layer.image().tryStyleImage();
            if (!image)
                continue;
            RefPtr client = m_renderer->existingStyleImageClient();
            if (!client || !image->hasClient(*client))
                return false;
        }
        return true;
    };

    // If images have the same characteristics and this element is already registered as a
    // client to the new images, there is nothing to do.
    if (fillImagesAreIdentical(oldLayers, newLayers) && isRegisteredWithNewFillImages())
        return;

    // A rebuilt style holds new images equal to the old ones.
    auto oldLayersHaveEqualImage = [&](const Style::Image& image) {
        return oldLayers && std::ranges::any_of(oldLayers->usedValues(), [&](auto& layer) {
            RefPtr oldImage = layer.image().tryStyleImage();
            return oldImage && *oldImage == image;
        });
    };

    // Add before removing, to avoid removing all clients of an image that is in both sets.
    if (newLayers) {
        for (auto& layer : newLayers->usedValues()) {
            if (RefPtr image = layer.image().tryStyleImage()) {
                image->addClient(protect(m_renderer->styleImageClient()));
                if (!oldLayersHaveEqualImage(*image))
                    m_renderer->didStartShowingImage(*image);
            }
        }
    }
    if (oldLayers) {
        for (auto& layer : oldLayers->usedValues()) {
            if (RefPtr image = layer.image().tryStyleImage()) {
                if (RefPtr client = m_renderer->existingStyleImageClient())
                    image->removeClient(*client);
            }
        }
    }
}

void StyleChangeInvalidation::updateImage(Style::Image* oldImage, Style::Image* newImage)
{
    if (oldImage == newImage)
        return;
    if (oldImage) {
        if (RefPtr client = m_renderer->existingStyleImageClient())
            oldImage->removeClient(*client);
    }
    if (newImage) {
        newImage->addClient(protect(m_renderer->styleImageClient()));
        if (!oldImage || *oldImage != *newImage)
            m_renderer->didStartShowingImage(*newImage);
    }
}

void StyleChangeInvalidation::updateShapeImage(const Style::ShapeOutside* oldShapeValue, const Style::ShapeOutside* newShapeValue)
{
    if (oldShapeValue || newShapeValue)
        updateImage(oldShapeValue ? oldShapeValue->tryStyleImage().get() : nullptr, newShapeValue ? newShapeValue->tryStyleImage().get() : nullptr);
}

} // namespace WebCore
