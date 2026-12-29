/*
 * Copyright (C) 1997 Martin Jones (mjones@kde.org)
 *           (C) 1997 Torben Weis (weis@kde.org)
 *           (C) 1998 Waldo Bastian (bastian@kde.org)
 *           (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2005-2025 Samuel Weinig (sam@webkit.org)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014-2019 Google Inc. All rights reserved.
 * Copyright (C) 2006 Alexey Proskuryakov (ap@nypop.com)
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
 *
 */

#include "config.h"
#include "BoxDecorationPainter.h"

#include "BackgroundPainter.h"
#include "BorderPainter.h"
#include "BorderShapePainter.h"
#include "ContainerNodeInlines.h"
#include "DocumentPage.h"
#include "GraphicsContext.h"
#include "HTMLFrameOwnerElement.h"
#include "InlineIteratorInlineBox.h"
#include "LocalFrameView.h"
#include "LocalFrameViewInlines.h"
#include "Page.h"
#include "PaintInfo.h"
#include "PaintSelectionFillTracker.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderLayerCompositor.h"
#include "RenderTable.h"
#include "RenderTableCell.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleImage.h"
#include "TablePainter.h"

namespace WebCore {
namespace Paint {
BoxDecorationPainter::BoxDecorationPainter(const DisplayIterator::UnfragmentedBox& box, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
    : m_box(box)
    , m_renderer(box.renderer())
    , m_paintInfo(paintInfo)
    , m_paintOffset(paintOffset)
{
}

void BoxDecorationPainter::paintBoxDecorations()
{
    if (!m_paintInfo.shouldPaintWithinRoot(m_renderer))
        return;

    if (CheckedPtr view = dynamicDowncast<RenderView>(m_renderer)) {
        paintViewBackground(*view);
        return;
    }
    if (CheckedPtr table = dynamicDowncast<RenderTable>(m_renderer)) {
        paintTableDecorations(*table);
        return;
    }
    if (CheckedPtr cell = dynamicDowncast<RenderTableCell>(m_renderer)) {
        paintTableCellDecorations(*cell);
        return;
    }

    auto paintRect = borderBoxRectForPainting(m_box, m_paintOffset);

    auto& theme = m_renderer->theme();
    paintRect = theme.adjustedPaintRect(m_renderer, paintRect);
    auto bleedAvoidance = determineBleedAvoidance();

    BackgroundPainter backgroundPainter { m_renderer, m_paintInfo };

    CheckedRef style = m_renderer->style();

    // FIXME: Should eventually give the theme control over whether the box shadow should paint, since controls could have
    // custom shadows of their own.
    bool shadowIsAppliedToBackground = BackgroundPainter::boxShadowShouldBeAppliedToBackground(m_renderer, paintRect.location(), bleedAvoidance, { });

    // An outer shadow is clipped out of the shape of a border-shape, so it abuts the shape along its outer edge. Composited separately,
    // their antialiased coverage along that edge doesn't add up to full coverage, so what is behind them shows through as a seam,
    // and we can't hide that by overlapping them if the box is translucent. Instead, composite the shadow and the shape (which is
    // rendered into a transparency layer below) as a group, adding the shape to the shadow so that the coverage sums.
    bool compositeOuterShadowAndShapeAsGroup = style->hasBorderShape() && bleedAvoidance == BleedAvoidance::UseTransparencyLayer && !shadowIsAppliedToBackground && BackgroundPainter::hasOuterBoxShadow(style.get());
    if (compositeOuterShadowAndShapeAsGroup)
        m_paintInfo.context().beginTransparencyLayer(1);

    if (!shadowIsAppliedToBackground)
        backgroundPainter.paintBoxShadow(paintRect, m_renderer->usedStyle(), Style::ShadowStyle::Normal, { true, true, true, true }, compositeOuterShadowAndShapeAsGroup ? BackgroundPainter::OuterShadowPainting::GroupedWithShape : BackgroundPainter::OuterShadowPainting::Independent);

    GraphicsContextStateSaver stateSaver(m_paintInfo.context(), false);
    if (bleedAvoidance == BleedAvoidance::UseTransparencyLayer) {
        // To avoid the background color bleeding out behind the border, we'll render background and border
        // into a transparency layer, and then clip that in one go (which requires setting up the clip before
        // beginning the layer).
        stateSaver.save();
        if (compositeOuterShadowAndShapeAsGroup)
            m_paintInfo.context().setCompositeOperation(CompositeOperator::PlusLighter);
        auto borderShape = BorderShapePainter::shapeForBorderRect(m_renderer->usedStyle(), paintRect);
        borderShape.clipToOuterShape(m_paintInfo.context(), m_renderer->documentState().pixelSnappingScaleFactor);
        m_paintInfo.context().beginTransparencyLayer(1);
    }

    // If we have a native theme appearance, paint that before painting our background.
    // The theme will tell us whether or not we should also paint the CSS background.
    bool borderOrBackgroundPaintingIsNeeded = true;
    if (style->hasUsedAppearance()) {
        if (RefPtr control = m_renderer->controlPartForRenderer())
            borderOrBackgroundPaintingIsNeeded = theme.paint(m_renderer, *control, m_paintInfo, paintRect);
        else
            borderOrBackgroundPaintingIsNeeded = theme.paint(m_renderer, m_paintInfo, paintRect);
    }

    BorderPainter borderPainter { m_box, m_paintInfo };

    if (borderOrBackgroundPaintingIsNeeded) {
        if (bleedAvoidance == BleedAvoidance::BackgroundOverBorder)
            borderPainter.paintBorder(paintRect, m_renderer->usedStyle(), bleedAvoidance);

        backgroundPainter.paintBackground(paintRect, bleedAvoidance);
        if (m_renderer->hasBackground())
            didPaintOverSelection(m_paintInfo, paintRect);

        if (style->hasUsedAppearance()) {
            if (RefPtr control = m_renderer->controlPartForDecorations())
                theme.paint(m_renderer, *control, m_paintInfo, paintRect);
            else
                theme.paintDecorations(m_renderer, m_paintInfo, paintRect);
        }
    }

    // An inset shadow and the border abut along the inner edge of a border-shape, but rendering them separately
    // can result in a visible seam. Instead, composite them together as a group. This only applies when there is a
    // border to abut, and not for border-image, which doesn't have complementary coverage along the inner edge.
    // With BleedAvoidance::UseTransparencyLayer, the background extends under the border and covers any seam, so
    // there's no need for a second layer nested inside that one.
    bool compositeInsetShadowAndBorderAsGroup = [&] {
        if (!style->hasBorderShape())
            return false;

        if (bleedAvoidance != BleedAvoidance::None)
            return false;

        if (!style->border().hasVisibleBorder() || m_renderer->borderImageIsLoadedAndCanBeRendered())
            return false;

        return BackgroundPainter::hasInsetBoxShadow(style.get());
    }();
    if (compositeInsetShadowAndBorderAsGroup)
        m_paintInfo.context().beginTransparencyLayer(1);

    backgroundPainter.paintBoxShadow(paintRect, m_renderer->usedStyle(), Style::ShadowStyle::Inset);

    if (bleedAvoidance != BleedAvoidance::BackgroundOverBorder) {
        bool paintCSSBorder = false;

        if (!style->hasUsedAppearance())
            paintCSSBorder = true;
        else if (borderOrBackgroundPaintingIsNeeded) {
            // The theme will tell us whether or not we should also paint the CSS border.
            if (RefPtr control = m_renderer->controlPartForBorderOnly())
                paintCSSBorder = theme.paint(m_renderer, *control, m_paintInfo, paintRect);
            else
                paintCSSBorder = theme.paintBorderOnly(m_renderer, m_paintInfo);
        }

        if (paintCSSBorder && (style->border().hasVisibleBorderDecoration() || style->hasBorderShape())) {
            GraphicsContextStateSaver borderStateSaver(m_paintInfo.context(), compositeInsetShadowAndBorderAsGroup);
            if (compositeInsetShadowAndBorderAsGroup)
                m_paintInfo.context().setCompositeOperation(CompositeOperator::PlusLighter);
            borderPainter.paintBorder(paintRect, m_renderer->usedStyle(), bleedAvoidance);
        }
    }

    if (compositeInsetShadowAndBorderAsGroup)
        m_paintInfo.context().endTransparencyLayer();


    if (bleedAvoidance == BleedAvoidance::UseTransparencyLayer) {
        m_paintInfo.context().endTransparencyLayer();
        stateSaver.restore();
    }

    if (compositeOuterShadowAndShapeAsGroup)
        m_paintInfo.context().endTransparencyLayer();
}

void BoxDecorationPainter::paintTableDecorations(const RenderTable& table)
{
    auto rect = borderBoxRectForPainting(m_box, m_paintOffset);

    BackgroundPainter backgroundPainter { table, m_paintInfo };

    auto bleedAvoidance = determineBleedAvoidance();
    if (!BackgroundPainter::boxShadowShouldBeAppliedToBackground(table, rect.location(), bleedAvoidance, { }))
        backgroundPainter.paintBoxShadow(rect, table.usedStyle(), Style::ShadowStyle::Normal);

    GraphicsContextStateSaver stateSaver(m_paintInfo.context(), false);
    if (bleedAvoidance == BleedAvoidance::UseTransparencyLayer) {
        // To avoid the background color bleeding out behind the border, we'll render background and border
        // into a transparency layer, and then clip that in one go (which requires setting up the clip before
        // beginning the layer).
        stateSaver.save();
        auto borderShape = BorderShapePainter::shapeForBorderRect(table.usedStyle(), rect);
        borderShape.clipToOuterShape(m_paintInfo.context(), table.documentState().deviceScaleFactor);
        m_paintInfo.context().beginTransparencyLayer(1);
    }

    backgroundPainter.paintBackground(rect, bleedAvoidance);
    backgroundPainter.paintBoxShadow(rect, table.usedStyle(), Style::ShadowStyle::Inset);

    if (table.style().border().hasVisibleBorderDecoration() && !table.collapseBorders())
        BorderPainter { m_box, m_paintInfo }.paintBorder(rect, table.usedStyle());

    if (bleedAvoidance == BleedAvoidance::UseTransparencyLayer)
        m_paintInfo.context().endTransparencyLayer();
}

void BoxDecorationPainter::paintTableCellDecorations(const RenderTableCell& cell)
{
    if (cell.isHiddenEmptyCell())
        return;

    CheckedPtr table = cell.table();

    auto paintRect = borderBoxRectForPainting(m_box, m_paintOffset);

    BackgroundPainter backgroundPainter { cell, m_paintInfo };
    backgroundPainter.paintBoxShadow(paintRect, cell.usedStyle(), Style::ShadowStyle::Normal);

    // Paint our cell background.
    TablePainter::paintBackgroundsBehindCell(downcast<DisplayIterator::TableCellBox>(m_box), m_paintInfo, m_paintOffset, cell, m_paintOffset);

    // For collapsed borders, we expand from inner edge to outer edge for inset shadow painting.
    LayoutRect insetShadowRect = paintRect;
    if (table->collapseBorders())
        insetShadowRect.expand(m_box.borderWidths());

    backgroundPainter.paintBoxShadow(insetShadowRect, cell.usedStyle(), Style::ShadowStyle::Inset);

    if (!cell.style().border().hasBorder() || table->collapseBorders())
        return;

    BorderPainter borderPainter { m_box, m_paintInfo };
    borderPainter.paintBorder(paintRect, cell.usedStyle());
}

// The table's decorations paint on the table grid box, which doesn't include the captions.
static void excludeTableCaptions(const DisplayIterator::UnfragmentedBox& table, LayoutRect& rect)
{
    auto writingMode = table.renderer().writingMode();
    for (auto child = DisplayIterator::firstChildFor(table); child; child.traverseNextSibling()) {
        CheckedRef caption = child->renderer();
        if (!caption->isRenderTableCaption())
            continue;
        auto captionExtent = (writingMode.isOrthogonal(caption->writingMode()) ? caption->logicalWidth() : caption->logicalHeight()) + caption->marginBefore(writingMode) + caption->marginAfter(writingMode);
        bool captionIsBefore = (caption->style().captionSide() != CaptionSide::Bottom) ^ writingMode.isBlockFlipped();
        if (writingMode.isHorizontal()) {
            rect.setHeight(rect.height() - captionExtent);
            if (captionIsBefore)
                rect.move(0_lu, captionExtent);
        } else {
            rect.setWidth(rect.width() - captionExtent);
            if (captionIsBefore)
                rect.move(captionExtent, 0_lu);
        }
    }
}

// A fieldset's border is centered on a legend that is taller than the border.
static void excludeFieldsetLegend(const RenderBlock& fieldset, LayoutRect& rect)
{
    auto intrinsicBorder = fieldset.intrinsicBorderForFieldset();
    if (!intrinsicBorder)
        return;
    CheckedPtr legend = fieldset.findFieldsetLegend();
    if (!legend)
        return;

    auto writingMode = fieldset.writingMode();
    auto styleBorderBefore = fieldset.borderBefore() - intrinsicBorder;
    if (writingMode.isHorizontal()) {
        auto offset = std::max(0_lu, (legend->borderBoxHeight() - styleBorderBefore) / 2);
        rect.setHeight(rect.height() - offset);
        if (writingMode.isBlockTopToBottom())
            rect.setY(rect.y() + offset);
    } else {
        auto offset = std::max(0_lu, (legend->borderBoxWidth() - styleBorderBefore) / 2);
        rect.setWidth(rect.width() - offset);
        if (writingMode.isBlockLeftToRight())
            rect.setX(rect.x() + offset);
    }
}

LayoutRect borderBoxRectForPainting(const DisplayIterator::UnfragmentedBox& box, const LayoutPoint& origin)
{
    auto rect = LayoutRect { origin, box.borderBoxSize() };
    CheckedRef renderer = box.renderer();
    if (renderer->isRenderTable())
        excludeTableCaptions(box, rect);
    if (renderer->isFieldset())
        excludeFieldsetLegend(downcast<RenderBlock>(renderer), rect);
    return rect;
}

static inline bool rendererObscuresBackground(const RenderElement& rootElement)
{
    CheckedRef style = rootElement.style();
    if (rootElement.usedStyle().visibility() != UsedVisibility::Visible || !style->opacity().isOpaque() || !style->transform().isNone() || !style->offsetPath().isNone())
        return false;

    if (rootElement.usedStyle().hasBorderRadius())
        return false;

    if (rootElement.isComposited())
        return false;

    if (rootElement.hasClipPath() && rootElement.isRenderOrLegacyRenderSVGRoot())
        return false;

    CheckedPtr rendererForBackground = protect(rootElement.view())->rendererForRootBackground();
    if (!rendererForBackground)
        return false;

    if (rendererForBackground->style().backgroundLayers().usedFirst().clip() == FillBox::Text
        || rendererForBackground->style().backgroundLayers().usedFirst().clip() == FillBox::BorderAreaText)
        return false;

    return true;
}

void BoxDecorationPainter::paintViewBackground(const RenderView& view)
{
    // Check to see if we are enclosed by a layer that requires complex painting rules. If so, we cannot blit
    // when scrolling, and we need to use slow repaints. Examples of layers that require this are transparent layers,
    // layers with reflections, or transformed layers.
    // FIXME: This needs to be dynamic. We should be able to go back to blitting if we ever stop being inside
    // a transform, transparency layer, etc.
    Ref document = view.document();
    Ref frameView = view.frameView();
    for (RefPtr element = document->ownerElement(); element && element->renderer(); element = element->document().ownerElement()) {
        CheckedPtr layer = element->renderer()->enclosingLayer();
        if (layer->cannotBlitToWindow()) {
            frameView->setCannotBlitToWindow();
            break;
        }

        if (CheckedPtr compositingLayer = layer->enclosingCompositingLayerForRepaint().layer) {
            if (!compositingLayer->backing()->paintsIntoWindow()) {
                frameView->setCannotBlitToWindow();
                break;
            }
        }
    }

    if (!view.shouldPaintBaseBackground())
        return;

    if (m_paintInfo.skipRootBackground())
        return;

    bool rootFillsViewport = false;
    bool rootObscuresBackground = false;
    auto shouldPropagateBackgroundPaintingToInitialContainingBlock = true;
    if (CheckedPtr rootRenderer = view.documentElementRenderer()) {
        // The document element's renderer is currently forced to be a block, but may not always be.
        CheckedPtr rootBox = dynamicDowncast<RenderBox>(*rootRenderer);
        rootFillsViewport = rootBox && !rootBox->x() && !rootBox->y() && rootBox->borderBoxWidth() >= view.borderBoxWidth() && rootBox->borderBoxHeight() >= view.borderBoxHeight();
        rootObscuresBackground = rendererObscuresBackground(*rootRenderer);
        shouldPropagateBackgroundPaintingToInitialContainingBlock = !!view.rendererForRootBackground();
    }

    RefPtr page = document->page();
    float pageScaleFactor = page ? page->pageScaleFactor() : 1;

    // If painting will entirely fill the view, no need to fill the background.
    if (rootFillsViewport && rootObscuresBackground && pageScaleFactor >= 1 && view.rootElementShouldPaintBaseBackground())
        return;

    // This code typically only executes if the root element's visibility has been set to hidden,
    // if there is a transform on the <html>, or if there is a page scale factor less than 1.
    // Only fill with a background color (typically white) if we're the root document,
    // since iframes/frames with no background in the child document should show the parent's background.
    // We use the base background color unless the backgroundShouldExtendBeyondPage setting is set,
    // in which case we use the document's background color.
    if (frameView->isTransparent()) // FIXME: This needs to be dynamic. We should be able to go back to blitting if we ever stop being transparent.
        frameView->setCannotBlitToWindow(); // The parent must show behind the child.
    else {
        const Color& documentBackgroundColor = frameView->documentBackgroundColor();
        const Color& backgroundColor = (shouldPropagateBackgroundPaintingToInitialContainingBlock && view.pageSettings().backgroundShouldExtendBeyondPage && documentBackgroundColor.isValid()) ? documentBackgroundColor : frameView->baseBackgroundColor();
        if (backgroundColor.isVisible()) {
            CompositeOperator previousOperator = m_paintInfo.context().compositeOperation();
            m_paintInfo.context().setCompositeOperation(CompositeOperator::Copy);
            m_paintInfo.context().fillRect(m_paintInfo.rect, backgroundColor);
            m_paintInfo.context().setCompositeOperation(previousOperator);
        } else
            m_paintInfo.context().clearRect(m_paintInfo.rect);
    }
}

BleedAvoidance BoxDecorationPainter::determineBleedAvoidance() const
{
    auto& context = m_paintInfo.context();

    if (context.paintingDisabled())
        return BleedAvoidance::None;

    CheckedRef style = m_renderer->style();

    // The background and the border of a border-shape abut along its outer edge. Render them into a layer, and clip the layer once, so that
    // the background can't show through along the antialiased edge. Without a border, there is nothing to abut the background.
    if (style->hasBorderShape() && style->hasBackground() && style->border().hasVisibleBorder() && !style->hasUsedAppearance() && !m_renderer->borderImageIsLoadedAndCanBeRendered())
        return BleedAvoidance::UseTransparencyLayer;

    if (!style->hasBackground() || !style->border().hasBorder() || !m_renderer->usedStyle().hasBorderRadius() || m_renderer->borderImageIsLoadedAndCanBeRendered())
        return BleedAvoidance::None;

    if (!m_renderer->theme().mayNeedBleedAvoidance(style))
        return BleedAvoidance::None;

    AffineTransform ctm = context.getCTM();
    FloatSize contextScaling(static_cast<float>(ctm.xScale()), static_cast<float>(ctm.yScale()));

    // Because LayoutRoundedRect uses IntRect internally the inset applied by the
    // BleedAvoidance::ShrinkBackground strategy cannot be less than one integer
    // layout coordinate, even with subpixel layout enabled. To take that into
    // account, we clamp the contextScaling to 1.0 for the following test so
    // that borderObscuresBackgroundEdge can only return true if the border
    // widths are greater than 2 in both layout coordinates and screen
    // coordinates.
    // This precaution will become obsolete if LayoutRoundedRect is ever promoted to
    // a sub-pixel representation.
    if (contextScaling.width() > 1)
        contextScaling.setWidth(1);
    if (contextScaling.height() > 1)
        contextScaling.setHeight(1);

    if (m_renderer->borderObscuresBackgroundEdge(contextScaling))
        return BleedAvoidance::ShrinkBackground;

    if (!style->hasUsedAppearance() && m_renderer->borderObscuresBackground() && backgroundHasOpaqueTopLayer())
        return BleedAvoidance::BackgroundOverBorder;

    return BleedAvoidance::UseTransparencyLayer;
}

bool BoxDecorationPainter::backgroundHasOpaqueTopLayer() const
{
    CheckedRef style = m_renderer->style();

    auto& topLayer = style->backgroundLayers().usedFirst();
    if (topLayer.clip() != FillBox::BorderBox)
        return false;

    // Clipped with local scrolling
    if (m_renderer->hasNonVisibleOverflow() && topLayer.attachment() == FillAttachment::LocalBackground)
        return false;

    if (topLayer.hasOpaqueImage(m_renderer) && topLayer.hasRepeatXY() && topLayer.image().tryStyleImage()->canRender(m_renderer.ptr()))
        return true;

    // If there is only one layer and no image, check whether the background color is opaque.
    if (style->backgroundLayers().usedLength() == 1 && !topLayer.hasImage()) {
        Color bgColor = style->visitedDependentUsedBackgroundColorApplyingColorFilter();
        if (bgColor.isOpaque())
            return true;
    }

    return false;
}

} // namespace Paint
} // namespace WebCore
