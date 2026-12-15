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

static bool canPropagateBackgroundToCanvas(const RenderElement& renderer)
{
    return renderer.isDocumentElementRenderer() || renderer.isBody();
}

static bool isOutOfFlowOrFloatingBoxWithStyle(const RenderElement& renderer, const Style::ComputedStyle& style)
{
    return is<RenderBox>(renderer) && (style.hasOutOfFlowPosition() || style.floating() != Float::None);
}

static bool isOrWillBeOutOfFlowOrFloatingBox(const RenderElement& renderer, const Style::ComputedStyle& newStyle)
{
    return isOutOfFlowOrFloatingBoxWithStyle(renderer, renderer.style()) || isOutOfFlowOrFloatingBoxWithStyle(renderer, newStyle);
}

static bool isOrWasOutOfFlowOrFloatingBox(const RenderElement& renderer, const Style::ComputedStyle& oldStyle)
{
    return isOutOfFlowOrFloatingBoxWithStyle(renderer, oldStyle) || isOutOfFlowOrFloatingBoxWithStyle(renderer, renderer.style());
}

static bool isFlexItem(const RenderElement& renderer)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    if (!box)
        return false;
    // RenderBox::isFlexItem() leaves out the items of RenderDeprecatedFlexibleBox, which lays out -webkit-box.
    return box->isFlexItem() || (box->parent() && box->parent()->isRenderDeprecatedFlexibleBox() && !box->isExcludedFromNormalLayout());
}

static bool isGridItem(const RenderElement& renderer)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    return box && box->isGridItem();
}

static bool isTablePart(const RenderElement& renderer)
{
    return renderer.isRenderTableSection() || renderer.isRenderTableRow() || renderer.isRenderTableCol() || renderer.isRenderTableCell();
}

static bool isInlineLevelBox(const RenderElement& renderer)
{
    // An outside list marker sits among the inline content of its parent but is not part of it, see RenderTreeBuilder::List.
    return renderer.isInline() && !renderer.isOutsideListMarker();
}

static bool isBlockLevelBox(const RenderElement& renderer)
{
    return is<RenderBox>(renderer) && !renderer.isInline() && !renderer.isFloatingOrOutOfFlowPositioned();
}

static bool isInitialContainingBlock(const RenderElement& renderer)
{
    return is<RenderView>(renderer);
}

static bool establishesInlineFormattingContext(const RenderElement& renderer)
{
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderer);
    return blockFlow && blockFlow->childrenInline();
}

static bool establishesFlexFormattingContext(const RenderElement& renderer)
{
    return renderer.isFlexibleBoxIncludingDeprecated();
}

static bool establishesGridFormattingContext(const RenderElement& renderer)
{
    return is<RenderGrid>(renderer);
}

static bool establishesTableFormattingContext(const RenderElement& renderer)
{
    return is<RenderTable>(renderer);
}

static bool isReplacedElement(const RenderElement& renderer)
{
    return is<RenderReplaced>(renderer);
}

static bool isFormControl(const RenderElement& renderer)
{
    return is<RenderTextControl>(renderer) || is<RenderMenuList>(renderer) || is<RenderListBox>(renderer);
}

#if ENABLE(MATHML)
static bool isMathMLBox(const RenderElement& renderer)
{
    return is<RenderMathMLBlock>(renderer);
}
#endif

static bool isListItem(const RenderElement& renderer)
{
    return is<RenderListItem>(renderer);
}

static bool isScrollbarPart(const RenderElement& renderer)
{
    return is<RenderScrollbarPart>(renderer);
}

static bool isRenderedByLegacySVGEngine(const RenderElement& renderer)
{
    if (renderer.pageSettings().layerBasedSVGEngineEnabled)
        return false;
    return is<LegacyRenderSVGModelObject>(renderer) || is<LegacyRenderSVGRoot>(renderer) || is<RenderSVGInline>(renderer) || is<RenderSVGBlock>(renderer);
}

void StyleChangeInvalidation::updateForInitialStyle()
{
    ASSERT(m_diff.result == Style::DifferenceResult::NewStyle);

    updateLayerForInitialStyle();
    invalidateNativeAppearance();

    // The box gets its first style before it is inserted into the tree, see RenderTreeUpdater::createRenderer(), so of the
    // work for the formatting context it lives in, only the shape-outside of a float applies, as in
    // invalidateAsOutOfFlowOrFloatingBoxAfterChange().
    if (m_renderer->isFloatingOrOutOfFlowPositioned())
        updateShapeOutside(nullptr);

    if (establishesTableFormattingContext(m_renderer))
        updateTableLayout(nullptr);
    else if (isReplacedElement(m_renderer))
        invalidateNaturalSizeForZoomChange(nullptr);
#if ENABLE(MATHML)
    else if (isMathMLBox(m_renderer))
        invalidateMathMLContent(nullptr);
#endif
    if (isFormControl(m_renderer)) {
        updateMenuListOptionsWidth(nullptr);
        updateListBoxOptionsWidth(nullptr);
        updateTextControlInnerElements();
    }

    // As invalidateViewAfterChange().
#if ENABLE(SMART_IMAGE_RESIZER)
    invalidateSmartImageResizer(nullptr);
#endif
    updateViewRegistrations(nullptr);
#if ENABLE(IOS_TOUCH_EVENTS) || PLATFORM(IOS_FAMILY)
    invalidateRenderingDependentRegions(nullptr);
#endif

    invalidateSVGResourceDependents(nullptr);
    // As updateReferencedResourcesAfterChange(). The legacy SVG resources cache registers a new renderer when it is
    // inserted, see RenderTreeBuilder::SVG::attach().
    m_renderer->updateReferencedSVGResources();
    updateImageClients(nullptr);
    // As notifyObserversAfterChange().
#if ENABLE(SPATIAL_PORTAL)
    notifySpatialPortal(nullptr);
#endif
    updateContentVisibilityDocumentState(nullptr);
    notifyElement(nullptr);
    notifyTextManipulationController();
}

void StyleChangeInvalidation::invalidateBeforeChange(const Style::ComputedStyle& newStyle)
{
    ASSERT(m_renderer->hasInitializedStyle());
    CheckedRef oldStyle = m_renderer->style();

    invalidateLayersBeforeChange(oldStyle, newStyle);

    if (isOrWillBeOutOfFlowOrFloatingBox(m_renderer, newStyle))
        invalidateAsOutOfFlowOrFloatingBoxBeforeChange(oldStyle, newStyle);

    if (isFlexItem(m_renderer))
        invalidateAsFlexItemBeforeChange(oldStyle, newStyle);
    else if (isInlineLevelBox(m_renderer))
        invalidateAsInlineLevelBoxBeforeChange(newStyle);
    else if (isBlockLevelBox(m_renderer))
        invalidateAsBlockLevelBoxBeforeChange(newStyle);

    invalidateAsContainingBlockBeforeChange(oldStyle, newStyle);

    if (establishesInlineFormattingContext(m_renderer))
        invalidateAsInlineFormattingContextRootBeforeChange(newStyle);
}

void StyleChangeInvalidation::invalidateAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(m_diff.result != Style::DifferenceResult::NewStyle);

    // The rest reads the layout state and the layer these set up.
    if (m_renderer->parent())
        m_renderer->setNeedsLayoutForStyleDifference(m_diff, &oldStyle);
    invalidateLayersAfterChange(oldStyle);

    // Repaints of descendants below, such as of the inner text of a text control and of the anonymous children, read the
    // outline auto ancestor bit this sets.
    updateOutlineAutoAfterChange(oldStyle);
    invalidateAncestorBackgroundObscurationAfterChange();
    invalidateNativeAppearance();
    if (isScrollbarPart(m_renderer))
        invalidateAsScrollbarPartAfterChange();

    // This reads whether the box needs layout, so it runs before anything below marks the box for other reasons.
    removePercentHeightDescendantAndMarkStaticPositionAfterChange(oldStyle);
    if (isOrWasOutOfFlowOrFloatingBox(m_renderer, oldStyle))
        invalidateAsOutOfFlowOrFloatingBoxAfterChange(oldStyle);
    // Inline-level boxes have no role here: their inline formatting context invalidates before the change, against the old
    // style (LineLayout::styleWillChange()), and finds the boxes that need layout when it lays out.
    if (isFlexItem(m_renderer))
        invalidateAsFlexItemAfterChange(oldStyle);
    else if (isGridItem(m_renderer))
        invalidateAsGridItemAfterChange(oldStyle);
    else if (isTablePart(m_renderer))
        invalidateAsTablePartAfterChange(oldStyle);
    else if (isBlockLevelBox(m_renderer))
        invalidateAsBlockLevelBoxAfterChange(oldStyle);
    if (m_renderer->isSVGRenderer())
        invalidateAsSVGRendererAfterChange(oldStyle);

    if (isInitialContainingBlock(m_renderer))
        invalidateAsInitialContainingBlockAfterChange(oldStyle);
    // This comes before invalidateAsContainingBlockAfterChange(), which reads needsLayout(), since the new styles can mark the
    // anonymous children, and so the box, for layout.
    restyleAnonymousChildrenAfterChange(oldStyle);
    invalidateAsContainingBlockAfterChange(oldStyle);
    if (establishesInlineFormattingContext(m_renderer))
        invalidateAsInlineFormattingContextRootAfterChange();
    else if (establishesFlexFormattingContext(m_renderer))
        invalidateAsFlexFormattingContextRootAfterChange(oldStyle);
    else if (establishesGridFormattingContext(m_renderer))
        invalidateAsGridFormattingContextRootAfterChange(oldStyle);
    else if (establishesTableFormattingContext(m_renderer))
        invalidateAsTableFormattingContextRootAfterChange(oldStyle);
    else if (isReplacedElement(m_renderer))
        invalidateReplacedContentAfterChange(oldStyle);
#if ENABLE(MATHML)
    else if (isMathMLBox(m_renderer))
        invalidateMathMLContent(&oldStyle);
#endif
    // A text control whose shadow tree generates no box has inline children, and a menu list is a flex container, so either can
    // also count as a formatting context root.
    if (isFormControl(m_renderer))
        invalidateFormControlInnerContentAfterChange(oldStyle);
    if (isListItem(m_renderer))
        invalidateAsListItemAfterChange(oldStyle);
    // Any box can start or stop being a scroll container.
    invalidateAsScrollContainerAfterChange(oldStyle);

    invalidateEnclosingScrollContainerAfterChange(oldStyle);
    invalidateCountersAndQuotesAfterChange(oldStyle);
    invalidateViewAfterChange(oldStyle);
    // The SVG resource clients read needsLayout() (CSSSVGResourceElementClient::resourceChanged()), so this comes after the
    // steps above, which can mark the enclosing scroll container, counters and anchor-positioned boxes for layout.
    invalidateSVGResourceDependents(&oldStyle);
    updateReferencedResourcesAfterChange(oldStyle);
    notifyObserversAfterChange(oldStyle);
}

void StyleChangeInvalidation::invalidateEnclosingScrollContainerAfterChange(const Style::ComputedStyle& oldStyle)
{
    invalidateEnclosingScrollSnapContainer(oldStyle);
    invalidateScrollAnchoring(oldStyle);
}

void StyleChangeInvalidation::invalidateCountersAndQuotesAfterChange(const Style::ComputedStyle& oldStyle)
{
    auto updateCounters = [&] {
        if (m_diff == Style::DifferenceResult::Layout && m_renderer->parent())
            RenderCounter::rendererStyleChanged(m_renderer, oldStyle, protect(m_renderer->style()));
    };
    updateCounters();

    auto invalidateQuotesAndCountersForStyleContainmentChange = [&] {
        RefPtr element = m_renderer->element();
        if (!element || !m_renderer->parent())
            return;
        // When effective style containment changes, quote and counter scoping
        // boundaries change, so all quotes and the counter tree need to be recalculated.
        if (Style::ContainmentChecker { oldStyle, *element }.shouldApplyStyleContainment() == m_renderer->shouldApplyStyleContainment())
            return;
        CheckedRef view = m_renderer->view();
        view->setHasQuotesNeedingUpdate(true);
        view->setHasCounterTreeNeedingUpdate(true);
    };
    invalidateQuotesAndCountersForStyleContainmentChange();
}

void StyleChangeInvalidation::invalidateViewAfterChange(const Style::ComputedStyle& oldStyle)
{
#if ENABLE(SMART_IMAGE_RESIZER)
    invalidateSmartImageResizer(&oldStyle);
#endif
    updateViewRegistrations(&oldStyle);

    // The root or body background propagates to the canvas, whose extended background, scrollbar overlay style and composited
    // root background the frame view and the compositor derive from it. For an inserted root or body, see
    // RenderElement::insertedIntoTree().
    auto invalidateCanvasBackground = [&] {
        if (!canPropagateBackgroundToCanvas(m_renderer))
            return;
        CheckedRef view = m_renderer->view();
        Ref frameView = view->frameView();
        frameView->updateExtendBackgroundIfNecessary();

        if (!is<RenderBox>(m_renderer))
            return;
        frameView->recalculateScrollbarOverlayStyle();
        if (m_diff != Style::DifferenceResult::Equal)
            protect(view->compositor())->rootOrBodyStyleChanged(m_renderer.get(), &oldStyle);
    };
    invalidateCanvasBackground();
#if ENABLE(IOS_TOUCH_EVENTS) || PLATFORM(IOS_FAMILY)
    invalidateRenderingDependentRegions(&oldStyle);
#endif
}

void StyleChangeInvalidation::updateReferencedResourcesAfterChange(const Style::ComputedStyle& oldStyle)
{
    auto updateLegacySVGResourcesCache = [&] {
        if (!isRenderedByLegacySVGEngine(m_renderer) || (is<RenderSVGInline>(m_renderer) && m_renderer->isAnonymous()))
            return;
        SVGResourcesCache::clientStyleChanged(m_renderer, m_diff, &oldStyle, protect(m_renderer->style()));
        if (CheckedPtr path = dynamicDowncast<LegacyRenderSVGPath>(m_renderer); path && !path->shouldGenerateMarkerPositions())
            path->clearMarkerPositions();
    };
    updateLegacySVGResourcesCache();

    if (m_diff >= Style::DifferenceResult::Repaint)
        m_renderer->updateReferencedSVGResources();

    auto clearSVGPaintServerCache = [&] {
        CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(m_renderer);
        if (!layerModelObject)
            return;
        // Drop the cached paint-server resolution only when fill/stroke actually changed. SVG animation
        // restyles the element every frame (e.g. the transform presentation attribute) without touching
        // fill/stroke, and the cache must survive those to be worthwhile.
        CheckedRef newStyle = layerModelObject->style();
        if (oldStyle.fill() == newStyle->fill() && oldStyle.stroke() == newStyle->stroke())
            return;
        layerModelObject->invalidateSVGPaintServerCache();
    };
    clearSVGPaintServerCache();

    updateImageClients(&oldStyle);
}

void StyleChangeInvalidation::notifyObserversAfterChange(const Style::ComputedStyle& oldStyle)
{
#if ENABLE(SPATIAL_PORTAL)
    scheduleSpatialPortalAnchorUpdate(oldStyle);
    notifySpatialPortal(&oldStyle);
#endif
    if (m_diff != Style::DifferenceResult::Equal)
        notifyFilterPrimitiveElement(oldStyle);
    updateContentVisibilityDocumentState(&oldStyle);
    notifyElement(&oldStyle);
    notifyAccessibilityOfInertOrVisibilityChange(oldStyle);
    notifyTextManipulationController();
#if !PLATFORM(IOS_FAMILY)
    scheduleCursorUpdate(oldStyle);
#endif
}

// Text gets its first style when it is attached, see RenderElement::didAttachChild().
void StyleChangeInvalidation::updateTextForInitialStyle(RenderText& text)
{
    CheckedRef newStyle = text.style();

    text.setUseBackslashAsYenSymbol(text.computeUseBackslashAsYenSymbol());
    // This marks the text for layout too.
    if (text.useBackslashAsYenSymbol() || !newStyle->textTransform().isNone() || newStyle->textSecurity() != TextSecurity::None)
        text.updateRenderedText();
    else {
        // The box is new, so no inline items refer to its content yet.
        text.updateLayoutBoxContent();
    }

    text.setHorizontalWritingMode(newStyle->writingMode().isHorizontal());

    if (CheckedPtr svgInlineText = dynamicDowncast<RenderSVGInlineText>(text)) {
        svgInlineText->updateScaledFont();
        // Setting the text marks the <text> ancestor for layout.
        if (RenderSVGInlineText::preservesSegmentBreaks(newStyle))
            svgInlineText->setText(RenderSVGInlineText::applySVGWhitespaceRules(svgInlineText->originalText(), true), true);
    }
}

void StyleChangeInvalidation::invalidateTextAfterChange(RenderText& text, Style::Difference diff, const Style::ComputedStyle& oldStyle)
{
    // There is no need to ever repaint here, since the parent of the text already did.
    ASSERT(diff.result != Style::DifferenceResult::NewStyle);
    CheckedRef newStyle = text.style();

    bool useBackslashAsYenSymbolChanged = oldStyle.fontCascade().useBackslashAsYenSymbol() != newStyle->fontCascade().useBackslashAsYenSymbol();
    if (useBackslashAsYenSymbolChanged)
        text.setUseBackslashAsYenSymbol(text.computeUseBackslashAsYenSymbol());

    auto needsRenderedTextUpdateOnly = [&] {
        if (useBackslashAsYenSymbolChanged)
            return true;
        if (oldStyle.textTransform() != newStyle->textTransform())
            return true;
        if (oldStyle.textSecurity() != newStyle->textSecurity())
            return true;
        return !newStyle->textTransform().isNone() && oldStyle.usedLocale() != newStyle->usedLocale();
    };
    // This marks the text for layout too.
    bool updatesRenderedText = needsRenderedTextUpdateOnly();
    if (updatesRenderedText)
        text.updateRenderedText();
    else {
        auto fontChanged = !oldStyle.fontCascadeEqual(newStyle);
        // Measuring depends on the font and white-space collapsing, and on the first-line font. It follows them even while live
        // content waits for its inline items to change. With a first-line style, inheritStyleFromParent() already updated it.
        if ((fontChanged || oldStyle.collapseWhiteSpace() != newStyle->collapseWhiteSpace()) && !text.mayHaveFirstLineStyle())
            LayoutIntegration::BoxTreeUpdater::updateSimplifiedMeasuring(text);
        // The secure text disc depends on the font.
        if (fontChanged && newStyle->textSecurity() != TextSecurity::None)
            text.layoutBoxContentDidChange();
        auto combinedTextMayHaveChanged = oldStyle.textCombine() != newStyle->textCombine()
            || (newStyle->textCombine() != TextCombine::None && (fontChanged || oldStyle.writingMode() != newStyle->writingMode()));
        if (combinedTextMayHaveChanged && LayoutIntegration::BoxTreeUpdater::updateCombinedText(text) && LayoutIntegration::LineLayout::containing(text)) {
            // Combined text is a single inline item.
            if (CheckedPtr container = LayoutIntegration::LineLayout::blockContainer(text))
                container->invalidateLineLayout(RenderBlockFlow::InvalidationReason::ContentChange);
        }
    }

    text.setHorizontalWritingMode(newStyle->writingMode().isHorizontal());

    CheckedPtr svgInlineText = dynamicDowncast<RenderSVGInlineText>(text);
    bool svgWhitespaceRulesChanged = false;
    if (svgInlineText) {
        svgInlineText->updateScaledFont();
        if (oldStyle.writingMode() != newStyle->writingMode() || oldStyle.unicodeBidi() != newStyle->unicodeBidi())
            svgInlineText->setHasValidTextMetrics(false);

        bool newPreserves = RenderSVGInlineText::preservesSegmentBreaks(newStyle);
        svgWhitespaceRulesChanged = RenderSVGInlineText::preservesSegmentBreaks(oldStyle) != newPreserves;
        // Setting the text marks the <text> ancestor for layout.
        if (svgWhitespaceRulesChanged)
            svgInlineText->setText(RenderSVGInlineText::applySVGWhitespaceRules(svgInlineText->originalText(), newPreserves), true);
    }

    if (diff != Style::DifferenceResult::Layout)
        return;

    if (!updatesRenderedText)
        text.setNeedsLayoutAndInvalidateContentLogicalWidths();

    // 'quotes' and the content language pick the quote mark.
    if (CheckedPtr fragment = dynamicDowncast<RenderTextFragment>(text); fragment && fragment->quoteType())
        fragment->view().setHasQuotesNeedingUpdate(true);

    // The <text> ancestor lays out its text, unless setting the text above already marked it.
    if (CheckedPtr textAncestor = svgInlineText && !svgWhitespaceRulesChanged ? RenderSVGText::locateRenderSVGTextAncestor(*svgInlineText) : nullptr)
        textAncestor->setNeedsLayout();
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

static bool visibilityOrForceHiddenChanged(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    return oldStyle.visibility() != newStyle.visibility() || oldStyle.isForceHidden() != newStyle.isForceHidden();
}

static void markCellDirtyWhenCollapsedBorderChanges(RenderTableCell* cell)
{
    if (!cell)
        return;
    cell->setNeedsLayoutAndInvalidateContentLogicalWidths();
}

NODELETE static bool borderWidthChanged(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    auto oldWidths = Style::effectiveBorderWidths(oldStyle);
    auto newWidths = Style::effectiveBorderWidths(newStyle);
    return oldWidths.left() != newWidths.left() || oldWidths.top() != newWidths.top() || oldWidths.right() != newWidths.right() || oldWidths.bottom() != newWidths.bottom();
}

static bool isNormalOrStretch(ItemPosition position)
{
    return position == ItemPosition::Normal || position == ItemPosition::Stretch;
}

void StyleChangeInvalidation::invalidateAsOutOfFlowOrFloatingBoxBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    ASSERT(isOrWillBeOutOfFlowOrFloatingBox(m_renderer, newStyle));
    invalidateContainingBlockForPositionChange(oldStyle, newStyle);
    invalidateEnclosingFragmentedFlowInfo(oldStyle, newStyle);
    // An inline formatting context places its floats and finds the static position of its out-of-flow boxes. A box that only
    // becomes one tells it as the inline-level or block-level box it is now.
    if (m_renderer->isFloatingOrOutOfFlowPositioned())
        notifyLineLayout(newStyle);
}

// FFC: a flex item that is about to go out of flow.
void StyleChangeInvalidation::invalidateAsFlexItemBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    ASSERT(isFlexItem(m_renderer));
    if (oldStyle.hasOutOfFlowPosition() || !newStyle.hasOutOfFlowPosition())
        return;
    CheckedRef box = downcast<RenderBox>(m_renderer);
    if (CheckedPtr flexContainer = dynamicDowncast<RenderFlexibleBox>(box->parent()))
        flexContainer->flexItemWillBeRemoved(box);
}

void StyleChangeInvalidation::invalidateAsInlineLevelBoxBeforeChange(const Style::ComputedStyle& newStyle)
{
    ASSERT(isInlineLevelBox(m_renderer));
    notifyLineLayout(newStyle);
}

// A block-level box, which an inline formatting context lays out when the box is inside an inline box.
void StyleChangeInvalidation::invalidateAsBlockLevelBoxBeforeChange(const Style::ComputedStyle& newStyle)
{
    ASSERT(isBlockLevelBox(m_renderer));
    notifyLineLayout(newStyle);
}

void StyleChangeInvalidation::notifyLineLayout(const Style::ComputedStyle& newStyle)
{
    if (CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(m_renderer))
        lineLayout->styleWillChange(m_renderer, newStyle, m_diff);
}

void StyleChangeInvalidation::invalidateAsInlineFormattingContextRootBeforeChange(const Style::ComputedStyle& newStyle)
{
    ASSERT(establishesInlineFormattingContext(m_renderer));
    // FIXME: It is highly unlikely that a style mutation has effect on both the formatting context the box lives in
    // and the one it establishes but calling only one would require to come up with a list of properties that only affects one or the other.
    CheckedRef blockFlow = downcast<RenderBlockFlow>(m_renderer);
    if (CheckedPtr lineLayout = blockFlow->inlineLayout())
        lineLayout->rootStyleWillChange(blockFlow, newStyle, m_diff);
}

void StyleChangeInvalidation::invalidateContainingBlockForPositionChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    ASSERT(isOrWillBeOutOfFlowOrFloatingBox(m_renderer, newStyle));
    CheckedRef box = downcast<RenderBox>(m_renderer);

    // When a layout hint happens and an object's position style changes, we have to do a layout
    // to dirty the render tree using the old position value now.
    if (box->parent() && oldStyle.position() != newStyle.position()) {
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(box); blockFlow && blockFlow->containsFloats() && !blockFlow->isFloating() && !blockFlow->isOutOfFlowPositioned() && newStyle.hasOutOfFlowPosition())
            blockFlow->markAllDescendantsWithFloatsForLayout();

        bool goesOutOfFlow = !oldStyle.hasOutOfFlowPosition() && newStyle.hasOutOfFlowPosition();
        if (goesOutOfFlow) {
            // We are about to go out of flow. Before that takes place, we need to mark the
            // current containing block chain for preferred widths recalculation.
            box->setNeedsLayoutAndInvalidateContentLogicalWidths();
        } else
            box->scheduleLayout(protect(box->markContainingBlocksForLayout()));

        auto parentNeedsLayout = [&] {
            if (oldStyle.position() != Style::PositionType::Static && newStyle.hasOutOfFlowPosition())
                return true;
            // Since top layer's containing block is driven by the associated element's state (see Element::isInTopLayerOrBackdrop)
            // and this state is set before the style changes, dirtying ancestors starting from the box fails to mark the current ancestor chain properly.
            return goesOutOfFlow && isInTopLayerOrBackdrop(oldStyle, protect(box->element()).get());
        };
        if (parentNeedsLayout())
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

// Any box can start or stop being the containing block of out-of-flow descendants, which then move to another one.
void StyleChangeInvalidation::invalidateAsContainingBlockBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    if (CheckedPtr boxModelObject = dynamicDowncast<RenderBoxModelObject>(m_renderer))
        boxModelObject->removeOutOfFlowBoxesIfNeededOnStyleChange(oldStyle, newStyle);
}

void StyleChangeInvalidation::invalidateLayersBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    auto dirtyVisibleContentStatus = [&] {
        // Keep layer hierarchy visibility bits up to date if visibility or skipped content state changes.
        if (Style::effectiveVisibility(oldStyle) != Style::effectiveVisibility(newStyle)) {
            if (CheckedPtr layer = m_renderer->enclosingLayer())
                layer->dirtyVisibleContentStatusIncludingAncestors();
        }

        if (oldStyle.usedContentVisibility() != newStyle.usedContentVisibility()) {
            if (CheckedPtr layer = m_renderer->enclosingLayer())
                layer->dirtyVisibleContentStatus();
        }
    };
    dirtyVisibleContentStatus();

    auto invalidateEventRegion = [&] {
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
                return protect(m_renderer->page())->shouldBuildEditableRegion();
#endif
            return false;
        };
        if (!needsInvalidateEventRegion())
            return;
        // Usually the event region gets updated as a result of paint invalidation. Here we need to request an update explicitly.
        if (CheckedPtr layer = m_renderer->enclosingLayer())
            layer->invalidateEventRegion(RenderLayer::EventRegionInvalidationReason::Style);
    };
    invalidateEventRegion();

    auto clearClipRects = [&] {
        // A layer repaint without a layer is a repaint, see RenderElement::adjustStyleDifference().
        if (m_diff != Style::DifferenceResult::RepaintLayer || !m_renderer->parent() || oldStyle.clip() == newStyle.clip())
            return;
        protect(downcast<RenderLayerModelObject>(m_renderer).layer())->clearClipRectsIncludingDescendants();
    };
    clearClipRects();

    // The canvas background, which the background of this box can become, paints outside the box, into the view's layer.
    if (is<RenderBox>(m_renderer) && canPropagateBackgroundToCanvas(m_renderer) && m_diff >= Style::DifferenceResult::Repaint)
        protect(m_renderer->view())->repaintRootContents();
}

void StyleChangeInvalidation::invalidateEnclosingFragmentedFlowInfo(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    if (m_renderer->fragmentedFlowState() == RenderObject::FragmentedFlowState::NotInsideFlow)
        return;
    ASSERT(m_renderer->enclosingFragmentedFlow());
    if (oldStyle.position() == newStyle.position())
        return;
    CheckedPtr newContainingBlock = RenderObject::containingBlockForPositionType(newStyle.position(), m_renderer);
    ASSERT(m_renderer->containingBlock() && newContainingBlock);
    if (m_renderer->containingBlock() == newContainingBlock || !newContainingBlock)
        return;
    if (CheckedPtr enclosingFragmentedFlow = m_renderer->enclosingFragmentedFlow(); enclosingFragmentedFlow && !newContainingBlock->isDescendantOf(enclosingFragmentedFlow.get()))
        enclosingFragmentedFlow->removeFlowChildInfo(m_renderer);
}

#if ENABLE(SMART_IMAGE_RESIZER)
void StyleChangeInvalidation::invalidateSmartImageResizer(const Style::ComputedStyle* oldStyle)
{
    if (CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer); box && box->imageResizerNeedsUpdateAfterStyleChange(oldStyle))
        box->view().setSmartImageResizerNeedsUpdate();
}
#endif

#if ENABLE(SPATIAL_PORTAL)
// The spatial portal controller of the parent element anchors its portals to their position anchors.
void StyleChangeInvalidation::scheduleSpatialPortalAnchorUpdate(const Style::ComputedStyle& oldStyle)
{
    if (!is<RenderLayerModelObject>(m_renderer))
        return;
    CheckedRef newStyle = m_renderer->style();
    if (oldStyle.positionAnchor() == newStyle->positionAnchor() && oldStyle.positionContext() == newStyle->positionContext())
        return;
    RefPtr parentElement = m_renderer->element() ? m_renderer->element()->parentElement() : nullptr;
    if (CheckedPtr controller = parentElement ? parentElement->spatialPortalController() : nullptr)
        controller->scheduleAnchorUpdate();
}

void StyleChangeInvalidation::notifySpatialPortal(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer);
    RefPtr element = box ? box->element() : nullptr;
    if (!element)
        return;
    CheckedRef newStyle = box->style();
    auto oldSpatial = oldStyle ? oldStyle->spatial() : SpatialType::None;
    if (oldSpatial != newStyle->spatial()) {
        // An element that starts establishing a portal gets its properties pushed with its new controller, see
        // updateSpatialPortalController(), and the properties only go to a controller.
        spatialPortalStyleDidChange(*element);
        return;
    }

    if (newStyle->spatial() != SpatialType::Portal)
        return;
    pushSpatialPortalProperties(*element, *box);
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    if (!oldStyle || oldStyle->environmentMap() != newStyle->environmentMap())
        notifyEnvironmentMapStyleDidChange(*element);
#endif
}
#endif

void StyleChangeInvalidation::invalidateNativeAppearance()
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
    if ((oldStyle && !oldStyle->shapeOutside().isNone()) || !newStyle->shapeOutside().isNone())
        box->updateShapeOutsideInfoAfterStyleChange(newStyle, oldStyle, m_diff);
}

void StyleChangeInvalidation::updateTableLayout(const Style::ComputedStyle* oldStyle)
{
    ASSERT(establishesTableFormattingContext(m_renderer));
    CheckedRef table = downcast<RenderTable>(m_renderer);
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
        table->setTableLayout(makeUnique<FixedTableLayout>(table.ptr()));
        return;
    }
    auto invalidateAllTableCellsContentLogicalWidths = [&] {
        if (!table->hasTableLayout())
            return;
        // Fixed table layout sets min/max preferred widths to clean without actually computing them (see FixedTableLayout::calcWidthArray).
        for (CheckedRef section : childrenOfType<RenderTableSection>(table.get())) {
            for (CheckedPtr row = section->firstRow(); row; row = row->nextRow()) {
                for (CheckedPtr cell = row->firstCell(); cell; cell = cell->nextCell())
                    cell->invalidateContentLogicalWidths();
            }
        }
    };
    invalidateAllTableCellsContentLogicalWidths();
    table->setTableLayout(makeUnique<AutoTableLayout>(table.ptr()));
}

void StyleChangeInvalidation::updateMenuListOptionsWidth(const Style::ComputedStyle* oldStyle)
{
    CheckedPtr menuList = dynamicDowncast<RenderMenuList>(m_renderer);
    if (!menuList)
        return;
    if (oldStyle && oldStyle->fontCascadeEqual(protect(menuList->style())) && oldStyle->textTransform() == menuList->style().textTransform())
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

void StyleChangeInvalidation::invalidateAsInitialContainingBlockAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isInitialContainingBlock(m_renderer));
    CheckedRef renderView = downcast<RenderView>(m_renderer);
    CheckedRef newStyle = renderView->style();

    bool writingModeChanged = newStyle->writingMode().computedWritingMode() != oldStyle.writingMode().computedWritingMode();
    bool directionChanged = newStyle->writingMode().bidiDirection() != oldStyle.writingMode().bidiDirection();

    if ((writingModeChanged || directionChanged) && renderView->frameView().pagination().mode != Pagination::Mode::Unpaginated)
        renderView->updateColumnProgressionFromStyle(newStyle);

    if (directionChanged)
        renderView->frameView().topContentDirectionDidChange();
}

// Menu lists and list boxes size themselves to their options, and text controls lay out the inner renderers of their shadow tree.
void StyleChangeInvalidation::invalidateFormControlInnerContentAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isFormControl(m_renderer));
    if (is<RenderMenuList>(m_renderer)) {
        updateMenuListOptionsWidth(&oldStyle);
        return;
    }
    if (is<RenderListBox>(m_renderer)) {
        updateListBoxOptionsWidth(&oldStyle);
        return;
    }
    CheckedRef textControl = downcast<RenderTextControl>(m_renderer);
    Ref formControlElement = textControl->textFormControlElement();

    auto repaintTextControlInnerText = [&] {
        // Repaint is expected to be propagated down to the shadow tree when non-inherited style property changes
        // (e.g. text-decoration-color) since that's where the value actually takes effect.
        if (RefPtr innerText = formControlElement->innerTextElement()) {
            if (CheckedPtr innerTextRenderer = innerText->renderer())
                innerTextRenderer->repaint();
        }
    };
    if (m_diff == Style::DifferenceResult::Repaint || m_diff == Style::DifferenceResult::RepaintIfText)
        repaintTextControlInnerText();

    updateTextControlInnerElements();

    auto markTextControlInnerRenderersForLayout = [&] {
        CheckedPtr singleLine = dynamicDowncast<RenderTextControlSingleLine>(textControl);
        if (!singleLine)
            return;
        if (CheckedPtr innerTextRenderer = singleLine->innerTextRenderer())
            innerTextRenderer->setNeedsLayout(MarkingBehavior::ContainingBlockChain);
        Ref input = downcast<HTMLInputElement>(formControlElement);
        if (RefPtr placeholder = input->placeholderElement()) {
            if (CheckedPtr placeholderRenderer = placeholder->renderer())
                placeholderRenderer->setNeedsLayout(MarkingBehavior::ContainingBlockChain);
        }
    };
    if (m_diff == Style::DifferenceResult::Layout)
        markTextControlInnerRenderersForLayout();
}

void StyleChangeInvalidation::updateTextControlInnerElements()
{
    CheckedPtr textControl = dynamicDowncast<RenderTextControl>(m_renderer);
    if (!textControl)
        return;
    Ref formControlElement = textControl->textFormControlElement();
    if (formControlElement->innerTextElement())
        formControlElement->updatePlaceholderVisibility();

    if (!is<RenderTextControlSingleLine>(*textControl))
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
}

void StyleChangeInvalidation::restyleAnonymousChildrenAfterChange(const Style::ComputedStyle& oldStyle)
{
    enum class AnonymousChildren : bool { All, BlockAndRuby };
    auto restyle = [&](AnonymousChildren anonymousChildren) {
        // FIXME: We could save this call when the change only affected non-inherited properties.
        CheckedRef parentStyle = m_renderer->style();
        for (CheckedRef elementChild : childrenOfType<RenderElement>(m_renderer.get())) {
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

            m_renderer->updateAnonymousChildStyle(newStyle);

            elementChild->setStyle(WTF::move(newStyle));
        }
    };

    if (m_renderer->isRenderTable() || m_renderer->isRenderTableSection() || m_renderer->isRenderTableRow())
        restyle(AnonymousChildren::All);
    else if (is<RenderBlock>(m_renderer) || m_renderer->isInlineBox())
        restyle(AnonymousChildren::BlockAndRuby);

    if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(m_renderer); blockFlow && blockFlow->multiColumnFlow())
        blockFlow->updateStylesForColumnChildren(&oldStyle);
}

void StyleChangeInvalidation::updateLayerForInitialStyle()
{
    CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(m_renderer);
    if (!layerModelObject)
        return;
    // A new renderer has no layer yet, so there is nothing to remove.
    ASSERT(!layerModelObject->hasLayer());

    // Whether the canvas is HDR depends on the dynamic range limit, and that decides whether it needs its own layer.
    if (CheckedPtr canvas = dynamicDowncast<RenderHTMLCanvas>(*layerModelObject))
        protect(canvas->canvasElement())->dynamicRangeLimitDidChange(layerModelObject->style().dynamicRangeLimit().toPlatformDynamicRangeLimit());

    if (CheckedPtr svgModelObject = dynamicDowncast<RenderSVGModelObject>(*layerModelObject))
        svgModelObject->updateCachedNominalTransform();

    if (layerModelObject->requiresLayer() && layerModelObject->createLayerIfAllowed())
        InspectorInstrumentation::didAddOrRemoveScrollbars(*layerModelObject);

    if (layerModelObject->layer())
        protect(layerModelObject->layer())->styleChanged(m_diff, nullptr);
}

void StyleChangeInvalidation::invalidateLayersAfterChange(const Style::ComputedStyle& oldStyle)
{
    CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(m_renderer);
    if (!layerModelObject)
        return;
    CheckedRef newStyle = layerModelObject->style();

    // Whether the canvas is HDR depends on the dynamic range limit, and that decides whether it needs its own layer.
    if (CheckedPtr canvas = dynamicDowncast<RenderHTMLCanvas>(*layerModelObject); canvas && newStyle->dynamicRangeLimit() != oldStyle.dynamicRangeLimit())
        protect(canvas->canvasElement())->dynamicRangeLimitDidChange(newStyle->dynamicRangeLimit().toPlatformDynamicRangeLimit());

    auto hadLayer = layerModelObject->hasLayer();
    auto layerWasSelfPainting = hadLayer && layerModelObject->layer()->isSelfPaintingLayer();

    // Read before updateCachedNominalTransform() and RenderLayer::styleChanged() refresh the transform.
    auto previousSVGTransform = layerModelObject->nominalTransformBeforeStyleChange(oldStyle);

    if (CheckedPtr svgModelObject = dynamicDowncast<RenderSVGModelObject>(*layerModelObject))
        svgModelObject->updateCachedNominalTransform();

    bool gainedOrLostLayer = false;
    if (layerModelObject->requiresLayer()) {
        if (layerModelObject->createLayerIfAllowed())
            gainedOrLostLayer = true;
    } else if (layerModelObject->layer() && layerModelObject->layer()->parent()) {
        gainedOrLostLayer = true;
        if (oldStyle.usedBlendMode() != BlendMode::Normal)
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
        auto wasTransformed = (layerModelObject->isRenderBox() || layerModelObject->isSVGLayerAwareRenderer()) && (oldStyle.affectsTransform() || layerModelObject->hasSVGTransform());
        if (wasTransformed)
            layerModelObject->setNeedsLayoutAndInvalidateContentLogicalWidths();
    }

    if (gainedOrLostLayer)
        InspectorInstrumentation::didAddOrRemoveScrollbars(*layerModelObject);

    if (layerModelObject->layer()) {
        protect(layerModelObject->layer())->styleChanged(m_diff, &oldStyle);
        if (hadLayer && layerModelObject->layer()->isSelfPaintingLayer() != layerWasSelfPainting)
            layerModelObject->setChildNeedsLayout();
    }

    if (previousSVGTransform)
        layerModelObject->markSVGTextForRelayoutIfScaleChanged(*previousSVGTransform, layerModelObject->nominalTransform());

    if (is<RenderSVGModelObject>(*layerModelObject)) {
        // A non-layer renderer with a clip-path or a mask is an atomic paint boundary, so rebuild the
        // enclosing layer's DOM-order paint cache when either is added or removed.
        if (oldStyle.clipPath().isNone() != newStyle->clipPath().isNone() || oldStyle.hasMask() != newStyle->hasMask()) {
            if (CheckedPtr layer = layerModelObject->enclosingLayer(); layer && layer->isSVGLayer())
                layer->dirtyChildrenInDOMOrderForSVG();
        }
    }

    if (is<RenderViewTransitionCapture>(*layerModelObject) && visibilityOrForceHiddenChanged(oldStyle, newStyle) && layerModelObject->hasLayer())
        layerModelObject->layer()->setNeedsCompositingLayerConnection();
}

void StyleChangeInvalidation::updateOutlineAutoAfterChange(const Style::ComputedStyle& oldStyle)
{
    if (!m_renderer->parent())
        return;

    bool hadOutlineAuto = oldStyle.outlineStyle() == OutlineStyle::Auto;
    bool hasOutlineAuto = m_renderer->style().outlineStyle() == OutlineStyle::Auto;
    if (hasOutlineAuto == hadOutlineAuto)
        return;
    m_renderer->updateOutlineAutoAncestor(hasOutlineAuto);
    m_renderer->issueRepaintForOutlineAuto(hasOutlineAuto ? m_renderer->usedStyle().outlineSize() : Style::effectiveOutlineSize(oldStyle, oldStyle.usedZoomForLength(), m_renderer->documentState().deviceScaleFactor));
}

void StyleChangeInvalidation::removePercentHeightDescendantAndMarkStaticPositionAfterChange(const Style::ComputedStyle& oldStyle)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer);
    if (!box || !box->needsLayout())
        return;
    RenderBlock::removePercentHeightDescendant(*box);

    // Normally we can do optimized positioning layout for absolute/fixed positioned objects. There is one special case, however, which is
    // when the positioned object's margin-before is changed. In this case the parent has to get a layout in order to run margin collapsing
    // to determine the new static position.
    CheckedRef newStyle = box->style();
    if (box->isOutOfFlowPositioned() && newStyle->hasStaticBlockPosition(box->isHorizontalWritingMode()) && oldStyle.marginBefore() != newStyle->marginBefore()
        && box->parent() && !box->parent()->normalChildNeedsLayout())
        protect(box->parent())->setChildNeedsLayout();
}

// SVG renderers lay themselves out, except the inline content of SVG text.
void StyleChangeInvalidation::invalidateAsSVGRendererAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(m_renderer->isSVGRenderer());
    if (m_diff == Style::DifferenceResult::Layout) {
        markLegacySVGGeometryForLayout(oldStyle);
        markSVGShapeForUpdate();
    }
    if (m_diff == Style::DifferenceResult::Repaint)
        updateLegacySVGRootBoxDecorations();
    invalidateCachedSVGTransformOrigin(oldStyle);
    if (m_diff >= Style::DifferenceResult::Repaint)
        repaintForSVGVisualOverflowChange(oldStyle);
}

void StyleChangeInvalidation::invalidateCachedSVGTransformOrigin(const Style::ComputedStyle& oldStyle)
{
    CheckedPtr svgModelObject = dynamicDowncast<RenderSVGModelObject>(m_renderer);
    if (!svgModelObject)
        return;
    CheckedRef newStyle = svgModelObject->style();
    if (oldStyle.transformOrigin() != newStyle->transformOrigin()
        || oldStyle.usedZoomForLength().value != newStyle->usedZoomForLength().value)
        svgModelObject->invalidateCachedTransformOrigin();
}

void StyleChangeInvalidation::markLegacySVGGeometryForLayout(const Style::ComputedStyle& oldStyle)
{
    CheckedRef newStyle = m_renderer->style();

    if (!isRenderedByLegacySVGEngine(m_renderer))
        return;
    m_renderer->invalidateCachedBoundaries();

    auto transformChanged = [&] {
        if (is<LegacyRenderSVGModelObject>(m_renderer))
            return newStyle->affectsTransform() || oldStyle.affectsTransform();
        if (!is<RenderSVGText>(m_renderer))
            return false;
        return oldStyle.affectsTransform() != newStyle->affectsTransform()
            || oldStyle.transform() != newStyle->transform()
            || oldStyle.translate() != newStyle->translate()
            || oldStyle.scale() != newStyle->scale()
            || oldStyle.rotate() != newStyle->rotate()
            || oldStyle.offsetPath() != newStyle->offsetPath();
    };
    if (transformChanged())
        m_renderer->setNeedsTransformUpdate();
}

void StyleChangeInvalidation::updateLegacySVGRootBoxDecorations()
{
    if (CheckedPtr legacyRoot = dynamicDowncast<LegacyRenderSVGRoot>(m_renderer))
        legacyRoot->setHasBoxDecorations(legacyRoot->hasVisibleBoxDecorationStyle());
}

void StyleChangeInvalidation::markSVGShapeForUpdate()
{
    if (CheckedPtr shape = dynamicDowncast<RenderSVGShape>(m_renderer))
        shape->setNeedsShapeUpdate();
}

void StyleChangeInvalidation::repaintForSVGVisualOverflowChange(const Style::ComputedStyle& oldStyle)
{
    CheckedPtr svgModelObject = dynamicDowncast<RenderSVGModelObject>(m_renderer);
    if (!svgModelObject)
        return;
    CheckedRef newStyle = svgModelObject->style();

    auto visualOverflowStyleChanged = [&] {
        if (newStyle->strokeWidth() != oldStyle.strokeWidth()
            || newStyle->capStyle() != oldStyle.capStyle()
            || newStyle->joinStyle() != oldStyle.joinStyle()
            || newStyle->strokeMiterLimit() != oldStyle.strokeMiterLimit())
            return true;

        if (newStyle->outlineStyle() != oldStyle.outlineStyle()
            || Style::effectiveOutlineWidth(newStyle) != Style::effectiveOutlineWidth(oldStyle)
            || Style::effectiveOutlineOffset(newStyle) != Style::effectiveOutlineOffset(oldStyle))
            return true;

        if (newStyle->clipPath() != oldStyle.clipPath()
            || newStyle->maskLayers() != oldStyle.maskLayers()
            || newStyle->filter() != oldStyle.filter())
            return true;

        if (newStyle->markerStart() != oldStyle.markerStart()
            || newStyle->markerMid() != oldStyle.markerMid()
            || newStyle->markerEnd() != oldStyle.markerEnd())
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

void StyleChangeInvalidation::invalidateNaturalSizeForZoomChange(const Style::ComputedStyle* oldStyle)
{
    ASSERT(isReplacedElement(m_renderer));
    CheckedRef replaced = downcast<RenderReplaced>(m_renderer);
    auto previousUsedZoom = oldStyle ? oldStyle->usedZoom() : Style::evaluate<float>(Style::ComputedStyle::initialZoom());
    if (previousUsedZoom != replaced->style().usedZoom())
        replaced->intrinsicSizeChanged();
}

void StyleChangeInvalidation::invalidateEnclosingScrollSnapContainer(const Style::ComputedStyle& oldStyle)
{
    if (!is<RenderLayerModelObject>(m_renderer) || oldStyle.scrollSnapDataEquivalent(protect(m_renderer->style())))
        return;
    // A single-axis scroll container in between makes the snap containers in each axis differ.
    CheckedPtr horizontalScrollSnapBox = m_renderer->enclosingScrollableContainer(BoxAxis::Horizontal);
    if (horizontalScrollSnapBox)
        horizontalScrollSnapBox->setNeedsLayout();
    if (CheckedPtr verticalScrollSnapBox = m_renderer->enclosingScrollableContainer(BoxAxis::Vertical); verticalScrollSnapBox && verticalScrollSnapBox != horizontalScrollSnapBox)
        verticalScrollSnapBox->setNeedsLayout();
}

void StyleChangeInvalidation::invalidateNaturalSize(const Style::ComputedStyle& oldStyle, bool objectViewBoxChanged)
{
    ASSERT(isReplacedElement(m_renderer));
    CheckedRef replaced = downcast<RenderReplaced>(m_renderer);
    CheckedRef newStyle = replaced->style();

    auto updateImageAltTextSize = [&] {
        CheckedPtr image = dynamicDowncast<RenderImage>(replaced);
        if (!image || !image->needsToSetSizeForAltText())
            return;
        if (!image->altText().isEmpty() && image->setImageSizeForAltText(protect(image->cachedImage())))
            image->repaintOrMarkForLayout(ImageSizeChangeForAltText);
        image->setNeedsToSetSizeForAltText(false);
    };
    updateImageAltTextSize();
    invalidateNaturalSizeForZoomChange(&oldStyle);

    // object-view-box affects the element's natural size, so layout is needed when
    // dimensions are auto. With explicit sizing, a repaint suffices (see StyleDifference.cpp).
    if (objectViewBoxChanged && (newStyle->logicalWidth().isAuto() || newStyle->logicalHeight().isAuto() || newStyle->logicalMinWidth().isAuto() || newStyle->logicalMinHeight().isAuto()))
        replaced->setNeedsLayout();

    auto updateImageForOrientationChange = [&] {
        CheckedPtr image = dynamicDowncast<RenderImage>(replaced);
        if (!image)
            return;
        if (oldStyle.imageOrientation() != newStyle->imageOrientation())
            image->repaintOrMarkForLayout(ImageSizeChangeNone);
#if ENABLE(MULTI_REPRESENTATION_HEIC)
        else if (image->isMultiRepresentationHEIC() && oldStyle.fontCascade() != newStyle->fontCascade())
            image->repaintOrMarkForLayout(ImageSizeChangeNone);
#endif
    };
    if (m_diff == Style::DifferenceResult::Layout)
        updateImageForOrientationChange();
}

void StyleChangeInvalidation::invalidateReplacedContentAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isReplacedElement(m_renderer));
    CheckedRef replaced = downcast<RenderReplaced>(m_renderer);
    CheckedRef newStyle = replaced->style();

    bool objectViewBoxChanged = newStyle->objectViewBox() != oldStyle.objectViewBox();
    invalidateNaturalSize(oldStyle, objectViewBoxChanged);


#if ENABLE(VIDEO)
    if (CheckedPtr video = dynamicDowncast<RenderVideo>(replaced)) {
        if (newStyle->objectFit() != oldStyle.objectFit())
            video->setNeedsLayout();
        // invalidateNaturalSize() only marks the box for layout for an object-view-box change when a size is auto. With explicit
        // sizing the compositing layer's cached crop rect and video gravity still need to be refreshed, which a plain repaint won't do on its own.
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

    if (is<RenderWidget>(replaced) && replaced->embeddedSVGRoot() && (oldStyle.objectFit() != newStyle->objectFit() || oldStyle.objectPosition() != newStyle->objectPosition() || objectViewBoxChanged))
        replaced->setNeedsLayout();

    updateWidget(oldStyle);
}

#if ENABLE(MATHML)
// MathML renderers lay out their content themselves.
void StyleChangeInvalidation::invalidateMathMLContent(const Style::ComputedStyle* oldStyle)
{
    ASSERT(isMathMLBox(m_renderer));
    CheckedRef mathBlock = downcast<RenderMathMLBlock>(m_renderer);
    bool mathStyleChanged = oldStyle && mathBlock->style().mathStyle() != oldStyle->mathStyle();
    // MathML displaystyle changes can affect layout.
    if (mathStyleChanged)
        mathBlock->setNeedsLayoutAndInvalidateContentLogicalWidths();

    if (CheckedPtr mathOperator = dynamicDowncast<RenderMathMLOperator>(mathBlock)) {
        mathOperator->resetMathOperator();
        mathOperator->resetStretchSize();
        // MathML displaystyle can affect isLargeOperatorInDisplayStyle()
        if (mathStyleChanged && !mathOperator->isAnonymous())
            mathOperator->updateTokenContent();
        return;
    }
    if (CheckedPtr token = dynamicDowncast<RenderMathMLToken>(mathBlock)) {
        token->setMathVariantGlyphDirty();
        return;
    }
    if (CheckedPtr root = dynamicDowncast<RenderMathMLRoot>(mathBlock))
        root->resetRadicalOperator();
}
#endif

void StyleChangeInvalidation::invalidateAsOutOfFlowOrFloatingBoxAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isOrWasOutOfFlowOrFloatingBox(m_renderer, oldStyle));
    CheckedRef box = downcast<RenderBox>(m_renderer);
    CheckedRef newStyle = box->style();

    // setNeedsLayout() doesn't mark the containing blocks when the box already needed layout, for example because it was
    // marked before going out of flow, and a position change can change them.
    if (oldStyle.position() != newStyle->position())
        box->scheduleLayout(protect(box->markContainingBlocksForLayout()));

    // shape-outside only applies to floats.
    updateShapeOutside(&oldStyle);

    if (box->isOutOfFlowPositioned() && oldStyle.originalDisplay().isBlockType() != newStyle->originalDisplay().isBlockType()) {
        if (CheckedPtr ancestor = RenderObject::containingBlockForPositionType(Style::PositionType::Static, box)) {
            ancestor->setNeedsLayout();
            ancestor->setOutOfFlowChildNeedsStaticPositionLayout();
        }
    }

    if (oldStyle.hasOutOfFlowPosition() != newStyle->hasOutOfFlowPosition()) {
        // A grid containing block sets the grid area of its out-of-flow boxes, see layoutOutOfFlowBox() in RenderBlock.cpp.
        box->clearGridAreaContentSize();
        if (oldStyle.hasOutOfFlowPosition()) {
            // When going from out-of-flow to inflow, the containing block gains new descendant content and its preferred width becomes invalid.
            if (CheckedPtr containingBlock = box->containingBlock())
                containingBlock->setNeedsLayoutAndInvalidateContentLogicalWidths();
        }
    }

    if (!box->isFloatingOrOutOfFlowPositioned())
        return;
    if (CheckedPtr block = dynamicDowncast<RenderBlock>(box); block && block->isLegend() && oldStyle.floating() == Float::None && newStyle->floating() != Float::None)
        block->setIsExcludedFromNormalLayout(false);
    if (m_diff == Style::DifferenceResult::Layout)
        invalidateFloatsIfFloatPropagationWasLost(oldStyle);
}

// FFC, and RenderDeprecatedFlexibleBox for -webkit-box: a flex item.
void StyleChangeInvalidation::invalidateAsFlexItemAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isFlexItem(m_renderer));
    CheckedRef box = downcast<RenderBox>(m_renderer);
    // Absolutely positioned children of a flex box are out-of-flow, and thus, not flex items. This means that we need to clear
    // any override content size set by our container, because it would likely be incorrect after the style change.
    if (oldStyle.hasOutOfFlowPosition() != box->style().hasOutOfFlowPosition() && box->isOutOfFlowPositioned()
        && (box->parent()->style().display().isFlexibleBox() || box->parent()->style().display().isDeprecatedFlexibleBox()))
        box->clearOverridingSize();
}

// GFC, or RenderGrid when the grid can't use it: a grid item.
void StyleChangeInvalidation::invalidateAsGridItemAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isGridItem(m_renderer));
    CheckedRef box = downcast<RenderBox>(m_renderer);
    CheckedRef newStyle = box->style();
    box->updateGridPositionAfterStyleChange(newStyle, oldStyle);
    // Absolutely positioned children of a grid are out-of-flow, and thus, not grid items. This means that we need to clear
    // any override content size set by our container, because it would likely be incorrect after the style change.
    if (oldStyle.hasOutOfFlowPosition() != newStyle->hasOutOfFlowPosition() && box->isOutOfFlowPositioned() && box->parent()->style().display().isGridFormattingContextBox())
        box->clearOverridingSize();
}

// Tables, which their renderers lay out: a section, row, column or cell.
void StyleChangeInvalidation::invalidateAsTablePartAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isTablePart(m_renderer));
    CheckedRef box = downcast<RenderBox>(m_renderer);
    CheckedRef newStyle = box->style();

    auto invalidateTableParts = [&] {
        CheckedPtr row = dynamicDowncast<RenderTableRow>(box);
        CheckedPtr column = dynamicDowncast<RenderTableCol>(box);
        CheckedPtr cell = dynamicDowncast<RenderTableCell>(box);
        CheckedPtr<RenderTable> table;
        if (CheckedPtr section = dynamicDowncast<RenderTableSection>(box))
            table = section->table();
        else if (row)
            table = row->table();
        else if (column)
            table = column->table();
        else if (cell)
            table = cell->table();
        if (table)
            table->invalidateCollapsedBordersAfterStyleChangeIfNeeded(oldStyle, newStyle, cell.get());

        if (row) {
            ASSERT(newStyle->display() == Style::DisplayType::TableRow);
            if (newStyle->logicalHeight() != oldStyle.logicalHeight()) {
                if (CheckedPtr section = row->section())
                    section->rowLogicalHeightChanged(row->rowIndex());
            }
            return;
        }

        if (column) {
            if (!table || oldStyle.width() == newStyle->width())
                return;
            table->recalcSectionsIfNeeded();
            for (CheckedRef section : childrenOfType<RenderTableSection>(*table)) {
                unsigned nEffCols = table->numEffCols();
                for (unsigned j = 0; j < nEffCols; j++) {
                    unsigned rowCount = section->numRows();
                    for (unsigned i = 0; i < rowCount; i++) {
                        if (CheckedPtr primaryCell = section->primaryCellAt(i, j))
                            primaryCell->invalidateContentLogicalWidths();
                    }
                }
            }
            return;
        }

        if (!cell)
            return;
        ASSERT(newStyle->display() == Style::DisplayType::TableCell);
        ASSERT(!cell->row() || cell->row()->rowIndexWasSet());
        if (cell->parent() && cell->section()) {
            auto rowWritingMode = cell->row()->writingMode();
            if (newStyle->logicalHeight(rowWritingMode) != oldStyle.logicalHeight(rowWritingMode))
                protect(cell->section())->rowLogicalHeightChanged(cell->rowIndex());
        }

        // Our intrinsic padding pushes us down to align with the baseline of other cells on the row. If our vertical-align
        // has changed then so will the padding needed to align with other cells - clear it so we can recalculate it from scratch.
        if (newStyle->verticalAlign() != oldStyle.verticalAlign() || newStyle->alignContent() != oldStyle.alignContent())
            cell->clearIntrinsicPadding();
    };
    invalidateTableParts();

    if (m_diff == Style::DifferenceResult::Layout)
        markTableCellsForCollapsedBorderChange(oldStyle);
}

void StyleChangeInvalidation::invalidateAsBlockLevelBoxAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isBlockLevelBox(m_renderer));
    if (m_diff == Style::DifferenceResult::Layout)
        invalidateFloatsIfFloatPropagationWasLost(oldStyle);
}

// The containing block of the box's descendants, whatever formatting context it establishes.
void StyleChangeInvalidation::invalidateAsContainingBlockAfterChange(const Style::ComputedStyle& oldStyle)
{
    // In paginated layout, descendants with page auto use this page value, and their break points are checked when their parent lays out.
    if (oldStyle.pageName() != m_renderer->style().pageName() && m_renderer->documentState().paginated) {
        for (CheckedRef descendant : descendantsOfType<RenderBox>(m_renderer.get()))
            descendant->setNeedsLayout(MarkingBehavior::OnlyThis);
    }

    CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer);
    if (!box)
        return;
    CheckedRef newStyle = box->style();

    if (RenderBlock::hasPercentHeightContainerMap() && box->firstChild() && oldStyle.writingMode().isHorizontal() != newStyle->writingMode().isHorizontal())
        RenderBlock::clearPercentHeightDescendantsFrom(*box);

    if (CheckedPtr fragmentedFlow = dynamicDowncast<RenderFragmentedFlow>(box); fragmentedFlow && oldStyle.writingMode().computedWritingMode() != fragmentedFlow->writingMode().computedWritingMode())
        fragmentedFlow->invalidateFragments();

    auto forceRelayoutChildrenForContentBoxChange = [&] {
        CheckedPtr block = dynamicDowncast<RenderBlock>(*box);
        // It's possible for our border/padding to change, but for the overall logical width of the block to
        // end up being the same. We keep track of this change so in layoutBlock, we can know to set relayoutChildren=true.
        if (!block || !block->needsLayout())
            return;
        // Out-of-flow boxes anchored to the padding box.
        if (block->contentBoxLogicalWidthChanged(oldStyle, newStyle) || (block->outOfFlowBoxes() && block->paddingBoxLogicalHeightChanged(oldStyle, newStyle)))
            block->setShouldForceRelayoutChildren(true);
    };
    if (m_diff == Style::DifferenceResult::Layout)
        forceRelayoutChildrenForContentBoxChange();
}

void StyleChangeInvalidation::invalidateAsInlineFormattingContextRootAfterChange()
{
    ASSERT(establishesInlineFormattingContext(m_renderer));
    CheckedRef blockFlow = downcast<RenderBlockFlow>(m_renderer);
    if (m_diff != Style::DifferenceResult::Layout || !blockFlow->selfNeedsLayout())
        return;
    for (auto walker = InlineWalker(blockFlow); !walker.atEnd(); walker.advance())
        protect(walker.current())->invalidateContentLogicalWidths();
}

// FFC, and RenderDeprecatedFlexibleBox for -webkit-box: a flex container.
void StyleChangeInvalidation::invalidateAsFlexFormattingContextRootAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(establishesFlexFormattingContext(m_renderer));
    if (CheckedPtr deprecatedFlexibleBox = dynamicDowncast<RenderDeprecatedFlexibleBox>(m_renderer)) {
        // The line clamp only applies to vertical boxes, see RenderDeprecatedFlexibleBox::layoutVerticalBox().
        if (!oldStyle.hasLegacyLineClamp() || oldStyle.boxOrient() == BoxOrient::Horizontal)
            return;
        CheckedRef newStyle = deprecatedFlexibleBox->style();
        if (newStyle->hasLegacyLineClamp() && newStyle->boxOrient() != BoxOrient::Horizontal)
            return;
        deprecatedFlexibleBox->clearLineClamp();
        return;
    }

    auto invalidateFlexItems = [&] {
        CheckedRef flexContainer = downcast<RenderFlexibleBox>(m_renderer);
        if (is<RenderMenuList>(flexContainer))
            return;
        CheckedRef newStyle = flexContainer->style();
        auto alignItemsStretchChanged = isNormalOrStretch(oldStyle.alignItems().resolve().position()) != isNormalOrStretch(newStyle->alignItems().resolve().position());
        for (CheckedRef flexItem : childrenOfType<RenderBox>(flexContainer.get())) {
            // Flex items that were previously stretching need to be relayed out so we
            // can compute new available cross axis space. This is only necessary for
            // stretching since other alignment values don't change the size of the
            // box.
            if (alignItemsStretchChanged && flexItem->style().alignSelf().isAuto())
                flexItem->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        }
    };
    if (m_diff == Style::DifferenceResult::Layout)
        invalidateFlexItems();
}

// Tables, which their renderers lay out: a table.
void StyleChangeInvalidation::invalidateAsTableFormattingContextRootAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(establishesTableFormattingContext(m_renderer));
    updateTableLayout(&oldStyle);
    CheckedRef table = downcast<RenderTable>(m_renderer);
    table->invalidateCollapsedBordersAfterStyleChangeIfNeeded(oldStyle, protect(table->style()), nullptr);
}

void StyleChangeInvalidation::invalidateFloatsIfFloatPropagationWasLost(const Style::ComputedStyle& oldStyle)
{
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(m_renderer);
    if (!blockFlow)
        return;
    // After our style changed, if we lose our ability to propagate floats into next sibling
    // blocks, then we need to find the top most parent containing that overhanging float and
    // then mark its descendants with floats for layout and clear all floats from its next
    // sibling blocks that exist in our float list. See bug 56299 and 62875.
    bool couldPropagateFloatIntoSibling = oldStyle.floating() == Float::None && !oldStyle.hasOutOfFlowPosition() && !RenderBox::avoidsFloats(*blockFlow, oldStyle);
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
}

// GFC, or RenderGrid when the grid can't use it: a grid container.
void StyleChangeInvalidation::invalidateAsGridFormattingContextRootAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(establishesGridFormattingContext(m_renderer));
    if (m_diff != Style::DifferenceResult::Layout)
        return;
    CheckedRef newStyle = m_renderer->style();
    CheckedRef grid = downcast<RenderGrid>(m_renderer);

    grid->clearIntrinsicLogicalHeightsForRowSizingFirstPass();

    auto hasDifferentTrackSizes = [&newStyle, &oldStyle](Style::GridTrackSizingDirection direction) {
        return newStyle->gridTemplateList(direction).sizes != oldStyle.gridTemplateList(direction).sizes;
    };

    if (oldStyle.writingMode().isOrthogonal(newStyle->writingMode())) {
        for (CheckedRef gridItem : childrenOfType<RenderGrid>(grid.get())) {
            if (gridItem->isSubgrid())
                gridItem->setNeedsItemPlacement();
        }
    }

    if (hasDifferentTrackSizes(Style::GridTrackSizingDirection::Columns) || hasDifferentTrackSizes(Style::GridTrackSizingDirection::Rows)) {
        for (CheckedRef gridItem : childrenOfType<RenderBox>(grid.get()))
            gridItem->setChildNeedsLayout();
    }

    auto stretchMayHaveChanged = [](ItemPosition oldPosition, ItemPosition newPosition) {
        return oldPosition != newPosition && (isNormalOrStretch(oldPosition) || isNormalOrStretch(newPosition));
    };
    if (stretchMayHaveChanged(oldStyle.alignItems().resolve().position(), newStyle->alignItems().resolve().position())
        || stretchMayHaveChanged(oldStyle.justifyItems().resolve().position(), newStyle->justifyItems().resolve().position())) {
        // Style changes on the grid container implying stretching (to-stretch) or
        // shrinking (from-stretch) require the affected items to be laid out again.
        // These logic only applies to 'stretch' since the rest of the alignment
        // values don't change the size of the box.
        // In any case, the items' overrideSize will be cleared and recomputed (if
        // necessary)  as part of the Grid layout logic, triggered by this style
        // change.
        for (CheckedRef gridItem : childrenOfType<RenderBox>(grid.get())) {
            if (gridItem->isOutOfFlowPositioned())
                continue;

            if (grid->selfAlignmentChangedToStretch(LogicalBoxAxis::Block, oldStyle, newStyle, gridItem)
                || grid->selfAlignmentChangedFromStretch(LogicalBoxAxis::Block, oldStyle, newStyle, gridItem)
                || grid->selfAlignmentChangedToStretch(LogicalBoxAxis::Inline, oldStyle, newStyle, gridItem)
                || grid->selfAlignmentChangedFromStretch(LogicalBoxAxis::Inline, oldStyle, newStyle, gridItem)) {
                gridItem->setNeedsLayout();
            }
        }
    }

    auto subgridDidChange = grid->subgridDidChange(oldStyle);
    auto isSubgridWithIndependentFormattingContextChange = [&] {
        if (newStyle->gridTemplateRows().subgrid || newStyle->gridTemplateColumns().subgrid)
            return RenderBlock::establishesIndependentFormattingContextIgnoringDisplayType(grid.get(), oldStyle) != RenderBlock::establishesIndependentFormattingContextIgnoringDisplayType(grid.get(), newStyle);
        return false;
    };
    if (grid->explicitGridDidResize(oldStyle)
        || grid->namedGridLinesDefinitionDidChange(oldStyle)
        || grid->implicitGridLinesDefinitionDidChange(oldStyle)
        || oldStyle.gridAutoFlow() != newStyle->gridAutoFlow()
        || newStyle->gridTemplateColumns().autoRepeatSizes.size()
        || newStyle->gridTemplateRows().autoRepeatSizes.size()
        || subgridDidChange == SubgridDidChange::Yes
        || isSubgridWithIndependentFormattingContextChange())
        grid->setNeedsItemPlacement(subgridDidChange);
}

void StyleChangeInvalidation::invalidateAsListItemAfterChange(const Style::ComputedStyle& oldStyle)
{
    ASSERT(isListItem(m_renderer));
    if (m_diff != Style::DifferenceResult::Layout)
        return;
    CheckedRef listItem = downcast<RenderListItem>(m_renderer);
    CheckedRef newStyle = listItem->style();
    if (oldStyle.usedCounterDirectives().map.get("list-item"_s) != newStyle->usedCounterDirectives().map.get("list-item"_s))
        listItem->usedCounterDirectivesChanged();
    if (listItem->outsideMarkerPosition())
        listItem->invalidateOutsideMarkerContainer();
}

void StyleChangeInvalidation::markTableCellsForCollapsedBorderChange(const Style::ComputedStyle& oldStyle)
{
    if (CheckedPtr row = dynamicDowncast<RenderTableRow>(m_renderer)) {
        // A row in a table has a parent, so invalidateAfterChange() already marked it for this Layout difference.
        CheckedPtr table = row->table();
        if (!table || !table->collapseBorders() || !borderWidthChanged(oldStyle, protect(row->style())))
            return;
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
        return;
    }

    CheckedPtr cell = dynamicDowncast<RenderTableCell>(m_renderer);
    CheckedPtr table = cell ? cell->table() : nullptr;
    if (!table || !table->collapseBorders())
        return;
    markCellDirtyWhenCollapsedBorderChanges(protect(table->cellBelow(cell.get())));
    markCellDirtyWhenCollapsedBorderChanges(protect(table->cellAbove(cell.get())));
    markCellDirtyWhenCollapsedBorderChanges(protect(table->cellBefore(cell.get())));
    markCellDirtyWhenCollapsedBorderChanges(protect(table->cellAfter(cell.get())));
}

void StyleChangeInvalidation::updateContentVisibilityDocumentState(const Style::ComputedStyle* oldStyle)
{
    RefPtr element = m_renderer->element();
    if (!element)
        return;
    CheckedRef newStyle = m_renderer->style();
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
}

void StyleChangeInvalidation::updateViewRegistrations(const Style::ComputedStyle* oldStyle)
{
    CheckedRef newStyle = m_renderer->style();
    CheckedRef renderView = m_renderer->view();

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
        if (Style::hasImageWithAttachment(newStyle->backgroundLayers(), FillAttachment::FixedBackground) && !m_renderer->pageSettings().fixedBackgroundsPaintRelativeToDocument) {
            newStyleSlowScroll = true;
            auto rootElementRendererHasBackground = [&] {
                CheckedPtr rootElementRenderer = m_renderer->document().documentElement()->renderer();
                return rootElementRenderer && rootElementRenderer->hasBackground();
            };
            bool drawsRootBackground = m_renderer->isDocumentElementRenderer() || (m_renderer->isBody() && !rootElementRendererHasBackground());
            if (drawsRootBackground && Style::hasEntirelyFixedBackground(newStyle->backgroundLayers()) && renderView->compositor().supportsFixedRootBackgroundCompositing())
                newStyleSlowScroll = false;
        }

        Ref frameView = renderView->frameView();
        if (frameView->hasSlowRepaintObject(m_renderer)) {
            if (!newStyleSlowScroll)
                frameView->removeSlowRepaintObject(m_renderer);
        } else if (newStyleSlowScroll)
            frameView->addSlowRepaintObject(m_renderer);
    };
    updateSlowRepaintObjectRegistration();

    auto updateViewportConstrainedObjectRegistration = [&] {
        CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(m_renderer);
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

    auto updateAnchorPositioningRegistrations = [&] {
        CheckedPtr boxModelObject = dynamicDowncast<RenderBoxModelObject>(m_renderer);
        if (!boxModelObject)
            return;
        if (Style::AnchorPositionEvaluator::isAnchor(newStyle))
            renderView->registerAnchor(*boxModelObject);
        else if (oldStyle && Style::AnchorPositionEvaluator::isAnchor(*oldStyle))
            renderView->unregisterAnchor(*boxModelObject);

        CheckedPtr box = dynamicDowncast<RenderBox>(*boxModelObject);
        if (!box || !oldStyle)
            return;
        bool wasAnchorPositioned = Style::AnchorPositionEvaluator::isAnchorPositioned(*oldStyle);
        bool isAnchorPositioned = Style::AnchorPositionEvaluator::isAnchorPositioned(newStyle);
        if (wasAnchorPositioned != isAnchorPositioned)
            renderView->frameView().clearCachedHasAnchorPositionedViewportConstrainedObjects();

        CheckedRef layoutContext = box->layoutContext();
        if (wasAnchorPositioned && !isAnchorPositioned) {
            // Only out-of-flow code manages these, so if we're changing we need to clear them.
            // Keep this in sync with RenderElement::clearViewRegistrations().
            layoutContext->unregisterAnchorScrollAdjusterFor(*box);
        }
        if ((box->layer() && m_diff == Style::DifferenceResult::Layout && box->hasNonVisibleOverflow()) || oldStyle->isOverflowVisible() != newStyle->isOverflowVisible())
            layoutContext->invalidateAnchorDependenciesForScroller(*box);
    };
    updateAnchorPositioningRegistrations();

    auto updateBoxRegistrations = [&] {
        CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer);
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
}

void StyleChangeInvalidation::invalidateSVGResourceDependents(const Style::ComputedStyle* oldStyle)
{
    auto invalidateGradientForStopChange = [&] {
        CheckedPtr stop = dynamicDowncast<RenderSVGGradientStop>(m_renderer);
        if (!stop)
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
    if (m_diff != Style::DifferenceResult::Equal)
        invalidateGradientForStopChange();

    SVGRenderSupport::styleChanged(m_renderer, oldStyle);

    if (oldStyle && m_diff >= Style::DifferenceResult::Repaint && m_diff <= Style::DifferenceResult::RepaintLayer)
        m_renderer->repaintClientsOfEnclosingSVGResourceContainer();
}

void StyleChangeInvalidation::invalidateAsScrollContainerAfterChange(const Style::ComputedStyle& oldStyle)
{
    CheckedPtr layerModelObject = dynamicDowncast<RenderLayerModelObject>(m_renderer);
    if (!layerModelObject)
        return;
    CheckedRef newStyle = layerModelObject->style();
    bool isDocumentElementRenderer = layerModelObject->isDocumentElementRenderer();

    auto updateScrollbarSteps = [&] {
        if (oldStyle.scrollPaddingEqual(newStyle))
            return;
        if (isDocumentElementRenderer)
            protect(layerModelObject->view().frameView())->updateScrollbarSteps();
        else if (CheckedPtr layer = layerModelObject->layer())
            layer->updateScrollbarSteps();
    };
    updateScrollbarSteps();

    auto updateListBoxScrollbarOrientation = [&] {
        CheckedPtr listBox = dynamicDowncast<RenderListBox>(*layerModelObject);
        if (!listBox || !listBox->hasScrollbar() || oldStyle.writingMode() == newStyle->writingMode())
            return;
        listBox->setHasScrollbar(listBox->scrollbarOrientationForWritingMode());
    };
    updateListBoxScrollbarOrientation();

    CheckedPtr box = dynamicDowncast<RenderBox>(*layerModelObject);
    CheckedPtr layer = layerModelObject->layer();
    if (!box || !layer)
        return;

    auto adjustScrollPositionForZoomChange = [&] {
        // If our zoom factor changes and we have a defined scrollLeft/Top, we need to adjust that value into the
        // new zoomed coordinate space.
        if (!box->hasNonVisibleOverflow() || oldStyle.usedZoom() == newStyle->usedZoom())
            return;
        if (CheckedPtr scrollableArea = layer->scrollableArea()) {
            ScrollPosition scrollPosition = scrollableArea->scrollPosition();
            float zoomScaleFactor = newStyle->usedZoom() / oldStyle.usedZoom();
            scrollPosition.scale(zoomScaleFactor);
            scrollableArea->setPostLayoutScrollPosition(scrollPosition);
        }
    };
    adjustScrollPositionForZoomChange();

    auto updateScrollbarSide = [&] {
        if (oldStyle.shouldPlaceVerticalScrollbarOnLeft() == newStyle->shouldPlaceVerticalScrollbarOnLeft())
            return;
        if (CheckedPtr scrollableArea = layer->scrollableArea())
            scrollableArea->scrollbarsController().scrollbarLayoutDirectionChanged(box->shouldPlaceVerticalScrollbarOnLeft() ? UserInterfaceLayoutDirection::RTL : UserInterfaceLayoutDirection::LTR);
    };
    updateScrollbarSide();

    // The document element's scrollbars are the frame view's.
    auto scrollbarOwner = [&] -> CheckedPtr<ScrollableArea> {
        if (isDocumentElementRenderer)
            return &box->view().frameView();
        return layer->scrollableArea();
    };

    auto updateScrollbarWidth = [&] {
        if (oldStyle.scrollbarWidth() == newStyle->scrollbarWidth())
            return;
        if (CheckedPtr scrollableArea = scrollbarOwner())
            scrollableArea->scrollbarWidthChanged(Style::toPlatform(newStyle->scrollbarWidth()));
    };
    updateScrollbarWidth();

    auto updateScrollbarColor = [&] {
        if (oldStyle.scrollbarColor() == newStyle->scrollbarColor())
            return;
        std::optional<ScrollbarColor> scrollbarColor;
        if (auto value = newStyle->scrollbarColor().tryValue()) {
            Style::ColorResolver colorResolver { newStyle.get() };
            scrollbarColor = ScrollbarColor {
                .thumbColor = colorResolver.colorResolvingCurrentColorApplyingColorFilter(value->thumb),
                .trackColor = colorResolver.colorResolvingCurrentColorApplyingColorFilter(value->track)
            };
        }
        if (CheckedPtr scrollableArea = scrollbarOwner())
            scrollableArea->scrollbarColorDidChange(scrollbarColor);
    };
    updateScrollbarColor();

#if ENABLE(DARK_MODE_CSS)
    auto invalidateScrollbarsForColorSchemeChange = [&] {
        if (oldStyle.colorScheme() == newStyle->colorScheme())
            return;
        if (CheckedPtr scrollableArea = scrollbarOwner())
            scrollableArea->invalidateScrollbars();
    };
    invalidateScrollbarsForColorSchemeChange();
#endif
}

void StyleChangeInvalidation::invalidateAsScrollbarPartAfterChange()
{
    ASSERT(isScrollbarPart(m_renderer));
    CheckedRef scrollbarPart = downcast<RenderScrollbarPart>(m_renderer);
    if (m_diff < Style::DifferenceResult::Repaint || scrollbarPart->part() == NoPart)
        return;
    if (RefPtr scrollbar = scrollbarPart->scrollbar())
        scrollbar->theme().invalidatePart(*scrollbar, scrollbarPart->part());
}

void StyleChangeInvalidation::updateWidget(const Style::ComputedStyle& oldStyle)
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

    RefPtr frameView = dynamicDowncast<LocalFrameView>(widget);
    if (!frameView)
        return;

    // If this is an iframe and its zoom or an ancestor's changed, the content's root zoom changes.
    if (oldStyle.usedZoom() != newStyle->usedZoom())
        protect(frameView->frame())->frameOwnerZoomDidChange();

    // This is a subset of RenderElement::visibleToHitTesting(), only considering styles. Keep in sync.
    auto isStyleVisibleToHitTesting = [](const Style::ComputedStyle& style) {
        return style.visibility() == Visibility::Visible && !style.isForceHidden() && style.usedPointerEvents() != PointerEvents::None;
    };

    // If this is a frame and its own or an ancestor's visibility to hit testing changes, the
    // iframe needs to check if it becomes scrollable.
    if (isStyleVisibleToHitTesting(oldStyle) != isStyleVisibleToHitTesting(newStyle))
        frameView->frameOwnerVisibleToHitTestingDidChange();

    // The content of a frame or an iframe follows the color scheme of its owner.
    if (m_diff >= Style::DifferenceResult::Repaint && (widgetRenderer->isRenderFrame() || widgetRenderer->isRenderIFrame())) {
        RefPtr document = widgetRenderer->document();
        if (document->useDarkAppearance(&oldStyle) != document->useDarkAppearance(newStyle.ptr())) {
            frameView->invalidateForFrameOwnerColorSchemeChange();
            protect(frameView->layoutContext())->scheduleLayout();
        }
    }
}

void StyleChangeInvalidation::notifyElement(const Style::ComputedStyle* oldStyle)
{
    CheckedRef newStyle = m_renderer->style();

#if ENABLE(VIDEO)
    auto notifyMediaElement = [&] {
        CheckedPtr media = dynamicDowncast<RenderMedia>(m_renderer);
        if (!media)
            return;
        Ref mediaElement = media->mediaElement();
        if (!oldStyle || visibilityOrForceHiddenChanged(*oldStyle, newStyle))
            mediaElement->visibilityDidChange();
        if (!oldStyle || newStyle->dynamicRangeLimit() != oldStyle->dynamicRangeLimit())
            mediaElement->dynamicRangeLimitDidChange(newStyle->dynamicRangeLimit().toPlatformDynamicRangeLimit());
        if (oldStyle && newStyle->transform() != oldStyle->transform())
            mediaElement->layoutSizeChanged();
    };
    notifyMediaElement();
#endif

#if ENABLE(MODEL_ELEMENT)
    auto notifyModelElement = [&] {
        CheckedPtr model = dynamicDowncast<RenderModel>(m_renderer);
        if (!model)
            return;
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
        if (!oldStyle || newStyle->dynamicRangeLimit() != oldStyle->dynamicRangeLimit())
            protect(model->modelElement())->dynamicRangeLimitDidChange(newStyle->dynamicRangeLimit().toPlatformDynamicRangeLimit());
#endif
#if ENABLE(SPATIAL_PORTAL) && ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
        if (!oldStyle || newStyle->environmentMap() != oldStyle->environmentMap())
            protect(model->modelElement())->environmentMapStyleDidChange();
#endif
    };
    notifyModelElement();
#endif

    auto notifySVGPathElement = [&] {
        if (!is<RenderSVGPath>(m_renderer) && !is<LegacyRenderSVGPath>(m_renderer))
            return;
        if (oldStyle && newStyle->d() == oldStyle->d())
            return;
        if (RefPtr pathElement = dynamicDowncast<SVGPathElement>(m_renderer->element()))
            pathElement->pathDidChange();
    };
    notifySVGPathElement();
}

void StyleChangeInvalidation::notifyFilterPrimitiveElement(const Style::ComputedStyle& oldStyle)
{
    CheckedRef newStyle = m_renderer->style();
    RefPtr<SVGFilterPrimitiveStandardAttributes> filterPrimitiveElement;
    if (CheckedPtr filterPrimitive = dynamicDowncast<RenderSVGResourceFilterPrimitive>(m_renderer))
        filterPrimitiveElement = &filterPrimitive->filterPrimitiveElement();
    else if (CheckedPtr legacyFilterPrimitive = dynamicDowncast<LegacyRenderSVGResourceFilterPrimitive>(m_renderer))
        filterPrimitiveElement = &legacyFilterPrimitive->filterPrimitiveElement();
    if (!filterPrimitiveElement)
        return;
    if (isAnyOf<SVGFEFloodElement, SVGFEDropShadowElement>(*filterPrimitiveElement)) {
        if (newStyle->floodColor() != oldStyle.floodColor())
            filterPrimitiveElement->primitiveAttributeChanged(SVGNames::flood_colorAttr);
        if (newStyle->floodOpacity() != oldStyle.floodOpacity())
            filterPrimitiveElement->primitiveAttributeChanged(SVGNames::flood_opacityAttr);
    } else if (isAnyOf<SVGFEDiffuseLightingElement, SVGFESpecularLightingElement>(*filterPrimitiveElement)) {
        if (newStyle->lightingColor() != oldStyle.lightingColor())
            filterPrimitiveElement->primitiveAttributeChanged(SVGNames::lighting_colorAttr);
    }
}

void StyleChangeInvalidation::invalidateScrollAnchoring(const Style::ComputedStyle& oldStyle)
{
    if (!m_renderer->parent() || !m_renderer->pageSettings().cssScrollAnchoringEnabled)
        return;

    auto boxMayHaveMoved = [&] {
        using enum Style::DifferenceResult;
        switch (m_diff.result) {
        case Equal:
        case Repaint:
        case RepaintIfText:
        case RepaintLayer:
        case NewStyle:
            return false;
        case RecompositeLayer:
        case Overflow:
            return m_diff.contextSensitiveProperties.contains(Style::DifferenceContextSensitiveProperty::Transform);
        case LayoutOutOfFlowMovementOnly:
        case OverflowAndOutOfFlowMovement:
        case Layout:
            return true;
        }
        return false;
    };
    CheckedRef newStyle = m_renderer->style();
    if (!boxMayHaveMoved() || !newStyle->scrollAnchoringSuppressionStyleDidChange(&oldStyle))
        return;

    auto findNearestScrollAnchoringController = [&] -> CheckedPtr<ScrollAnchoringController> {
        // At this point we can't find the appropriate enclosing ScrollAnchoringController, because we haven't done layout.
        // We will, however, have created a ScrollAnchoringController for potentially scrollable ancestors, so store
        // the bit there. It will be propagated later. FIXME: Propagation not implemented yet.
        // Note that this doesn't do a containing block walk; the spec talks about "element within the scrollable element".
        for (CheckedPtr ancestor = m_renderer->parent(); ancestor; ancestor = ancestor->parent()) {
            if (ancestor->hasLayer()) {
                if (CheckedPtr scrollableArea = downcast<RenderLayerModelObject>(*ancestor).layer()->scrollableArea()) {
                    if (CheckedPtr controller = scrollableArea->scrollAnchoringController())
                        return controller;
                }
            }
        }
        return protect(m_renderer->view().frameView())->scrollAnchoringController();
    };

    // https://drafts.csswg.org/css-scroll-anchoring/#suppression-triggers
    // Any change to the computed value of the position property...
    if (newStyle->outOfFlowPositionStyleDidChange(&oldStyle)) {
        if (CheckedPtr controller = findNearestScrollAnchoringController())
            controller->notifyChildHadSuppressingStyleChange(m_renderer);
    }

    LOG_WITH_STREAM(ScrollAnchoring, stream << "StyleChangeInvalidation::invalidateScrollAnchoring: scroll anchoring suppression style change on " << m_renderer.get());
    m_renderer->setScrollAnchoringSuppressionStyleChanged(true);
}

void StyleChangeInvalidation::invalidateAncestorBackgroundObscurationAfterChange()
{
    // Our opaqueness might have changed without triggering layout.
    if (m_diff < Style::DifferenceResult::Repaint || m_diff > Style::DifferenceResult::RepaintLayer)
        return;
    if (CheckedPtr box = dynamicDowncast<RenderBox>(m_renderer))
        box->invalidateAncestorBackgroundObscurationStatus();
}

void StyleChangeInvalidation::notifyAccessibilityOfInertOrVisibilityChange(const Style::ComputedStyle& oldStyle)
{
    CheckedRef newStyle = m_renderer->style();
    bool visibilityOrZIndexChanged = effectiveVisibilityOrZIndexChanged(oldStyle, newStyle);
    bool inertChanged = oldStyle.effectiveInert() != newStyle->effectiveInert();
    if (!visibilityOrZIndexChanged && !inertChanged)
        return;
    if (CheckedPtr cache = m_renderer->document().existingAXObjectCache())
        cache->onInertOrVisibilityChange(m_renderer);
}

void StyleChangeInvalidation::notifyTextManipulationController()
{
    RefPtr element = m_renderer->element();
    if (!element || !element->shouldNotifyTextManipulationControllerIfDisplayed() || m_renderer->isSkippedContent())
        return;
    element->clearShouldNotifyTextManipulationControllerIfDisplayed();
    if (CheckedPtr textManipulationController = m_renderer->document().textManipulationControllerIfExists())
        textManipulationController->didAddOrCreateRendererForNode(*element);
}

// Document::invalidateRenderingDependentRegions() only updates the touch event and event tracking regions of iOS.
#if ENABLE(IOS_TOUCH_EVENTS) || PLATFORM(IOS_FAMILY)
void StyleChangeInvalidation::invalidateRenderingDependentRegions(const Style::ComputedStyle* oldStyle)
{
    auto regionsMayHaveChanged = [&] {
        if (oldStyle && effectiveVisibilityOrZIndexChanged(*oldStyle, protect(m_renderer->style())))
            return true;
#if ENABLE(IOS_TOUCH_EVENTS)
        // The layer may have moved.
        if (m_renderer->hasLayer() && (m_diff == Style::DifferenceResult::RecompositeLayer || m_diff >= Style::DifferenceResult::LayoutOutOfFlowMovementOnly))
            return true;
#endif
        return false;
    };
    if (regionsMayHaveChanged())
        protect(m_renderer->document())->invalidateRenderingDependentRegions();
}
#endif

#if !PLATFORM(IOS_FAMILY)
void StyleChangeInvalidation::scheduleCursorUpdate(const Style::ComputedStyle& oldStyle)
{
    if (!m_renderer->parent() || oldStyle.cursor() == protect(m_renderer->style())->cursor())
        return;
    protect(m_renderer->frame().eventHandler())->scheduleCursorUpdate();
}
#endif

void StyleChangeInvalidation::updateImageClients(const Style::ComputedStyle* oldStyle)
{
    auto updateImagesInStyle = [&](const Style::ComputedStyle* style, const Style::ComputedStyle* previousStyle) {
        if (!style && !previousStyle)
            return;
        if ((style && Style::hasImageInAnyLayer(style->backgroundLayers())) || (previousStyle && Style::hasImageInAnyLayer(previousStyle->backgroundLayers())))
            updateFillImages(previousStyle ? &previousStyle->backgroundLayers() : nullptr, style ? &style->backgroundLayers() : nullptr);
        if ((style && Style::hasImageInAnyLayer(style->maskLayers())) || (previousStyle && Style::hasImageInAnyLayer(previousStyle->maskLayers())))
            updateFillImages(previousStyle ? &previousStyle->maskLayers() : nullptr, style ? &style->maskLayers() : nullptr);
        updateImage(previousStyle ? previousStyle->borderImageSource().tryStyleImage().get() : nullptr, style ? style->borderImageSource().tryStyleImage().get() : nullptr);
        updateImage(previousStyle ? previousStyle->maskBorderSource().tryStyleImage().get() : nullptr, style ? style->maskBorderSource().tryStyleImage().get() : nullptr);
        updateImage(previousStyle ? previousStyle->shapeOutside().tryStyleImage().get() : nullptr, style ? style->shapeOutside().tryStyleImage().get() : nullptr);
    };

    CheckedRef newStyle = m_renderer->style();
    updateImagesInStyle(newStyle.ptr(), oldStyle);

    // The first-line style can have images of its own.
    updateImagesInStyle(protect(newStyle->pseudoElementStyle({ PseudoElementType::FirstLine })), oldStyle ? protect(oldStyle->pseudoElementStyle({ PseudoElementType::FirstLine })) : nullptr);

    if (isListItem(m_renderer))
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

} // namespace WebCore
