/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2005-2026 Samuel Weinig (sam@webkit.org)
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2010-2018 Google Inc. All rights reserved.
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
#include "RenderElement.h"

#include "AXObjectCache.h"
#include "AnchorPositionEvaluator.h"
#include "BorderShapePainter.h"
#include "CachedResourceLoader.h"
#include "ContainerNodeInlines.h"
#include "ContentVisibilityDocumentState.h"
#include "DocumentPage.h"
#include "DocumentResourceLoader.h"
#include "DocumentView.h"
#include "ElementChildIteratorInlines.h"
#include "ElementRareData.h"
#include "EventHandler.h"
#include "FocusController.h"
#include "FrameSelection.h"
#include "HTMLAnchorElement.h"
#include "HTMLBodyElement.h"
#include "HTMLHtmlElement.h"
#include "HTMLImageElement.h"
#include "HTMLNames.h"
#include "HTMLTableCellElement.h"
#include "HTMLTableElement.h"
#include "ImageAnimationTimeline.h"
#include "InlineIteratorLineBox.h"
#include "InlineIteratorTextBox.h"
#include "InlineWalker.h"
#include "InspectorInstrumentation.h"
#include "LayoutElementBox.h"
#include "LayoutIntegrationBoxTreeUpdater.h"
#include "LayoutIntegrationLineLayout.h"
#include "LocalFrame.h"
#include "LocalFrameViewLayoutContext.h"
#include "Logging.h"
#include "OutlinePainter.h"
#include "Page.h"
#include "PaintDispatcher.h"
#include "PathUtilities.h"
#include "ReferencedSVGResources.h"
#include "RenderAncestorIterator.h"
#include "RenderBlock.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderChildIterator.h"
#include "RenderCounter.h"
#include "RenderDeprecatedFlexibleBox.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderFragmentContainer.h"
#include "RenderFragmentedFlow.h"
#include "RenderGeometryMap.h"
#include "RenderGrid.h"
#include "RenderImage.h"
#include "RenderIterator.h"
#include "RenderLayer.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerInlines.h"
#include "RenderLayerSVGAdditionsInlines.h"
#include "RenderLayerScrollableArea.h"
#include "RenderLineBreak.h"
#include "RenderListItem.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderObjectInlines.h"
#include "RenderSVGResourceContainer.h"
#include "RenderSVGText.h"
#include "RenderSVGViewportContainer.h"
#include "RenderTableCaption.h"
#include "RenderTableCell.h"
#include "RenderTableCol.h"
#include "RenderTableRow.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "RenderTreeBuilder.h"
#include "RenderTreeBuilderRuby.h"
#include "RenderView.h"
#include "ResolvedStyle.h"
#include "SVGElementTypeHelpers.h"
#include "SVGLengthContext.h"
#include "SVGRenderSupport.h"
#include "SVGSVGElement.h"
#include "ScrollAnchoringController.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleDifference.h"
#include "StylePendingResources.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleResolver.h"
#include "StyleScope.h"
#include "Styleable.h"
#include "TextAutoSizing.h"
#include "TextManipulationController.h"
#include "ViewTransition.h"
#include <wtf/MathExtras.h>
#include <wtf/ScopedLambda.h>
#include <wtf/StackStats.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

#if ENABLE(CONTENT_CHANGE_OBSERVER)
#include "ContentChangeObserver.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderElement);

struct SameSizeAsRenderElement : public RenderObject, private Layout::ElementBox {
    SingleThreadPackedWeakPtr<RenderObject> firstChild;
    SingleThreadPackedWeakPtr<RenderObject> lastChild;
    unsigned bitfields : 21;
};

float opacity(const RenderElement& renderer)
{
    return renderer.opacity();
}

static_assert(sizeof(RenderElement) == sizeof(SameSizeAsRenderElement), "RenderElement should stay small");

NODELETE static Visibility visibilityIncludingForceHidden(const Style::ComputedStyle& style)
{
    return style.isForceHidden() ? Visibility::Hidden : style.visibility();
}

inline RenderElement::RenderElement(Type type, ContainerNode& elementOrDocument, UniqueRef<Style::ComputedStyle>&& style, OptionSet<TypeFlag> flags, TypeSpecificFlags typeSpecificFlags)
    : RenderObject(type, elementOrDocument, flags, typeSpecificFlags)
    , Layout::ElementBox(WTF::move(style), LayoutIntegration::BoxTreeUpdater::elementAttributes(*this))
    , m_firstChild(nullptr)
    , m_lastChild(nullptr)
{
    ASSERT(RenderObject::isRenderElement());
    ASSERT(&RenderObject::layoutBox() == &layoutBox());
}

RenderElement::RenderElement(Type type, Element& element, UniqueRef<Style::ComputedStyle>&& style, OptionSet<TypeFlag> baseTypeFlags, TypeSpecificFlags typeSpecificFlags)
    : RenderElement(type, static_cast<ContainerNode&>(element), WTF::move(style), baseTypeFlags, typeSpecificFlags)
{
}

RenderElement::RenderElement(Type type, Document& document, UniqueRef<Style::ComputedStyle>&& style, OptionSet<TypeFlag> baseTypeFlags, TypeSpecificFlags typeSpecificFlags)
    : RenderElement(type, static_cast<ContainerNode&>(document), WTF::move(style), baseTypeFlags, typeSpecificFlags)
{
}

RenderElement::~RenderElement()
{
    // Do not add any code here. Add it to willBeDestroyed() instead.
    ASSERT(!m_firstChild);
}

NODELETE static RefPtr<Style::Image> minimallySupportedContentDataImage(const Style::Content& content)
{
    // Minimal support for content properties replacing an entire element.
    // Works only if we have exactly one piece of content and it's a URL.
    // Otherwise acts as if we didn't support this feature.
    auto* data = content.tryData();
    if (!data)
        return nullptr;
    if (data->visible.size() != 1)
        return nullptr;
    auto* image = std::get_if<Style::Content::Image>(&data->visible[0]);
    if (!image)
        return nullptr;
    return image->image.value.ptr();
}

bool RenderElement::isContentDataSupported(const Style::Content& content)
{
    return minimallySupportedContentDataImage(content) != nullptr;
}

RenderPtr<RenderElement> RenderElement::createFor(Element& element, UniqueRef<Style::ComputedStyle>&& style, OptionSet<ConstructBlockLevelRendererFor> rendererTypeOverride)
{
    if (!rendererTypeOverride) {
        if (RefPtr styleImage = minimallySupportedContentDataImage(style->content()); styleImage && !element.isPseudoElement()) {
            Style::loadPendingResources(style, protect(element.document()), &element);
            auto image = createRenderer<RenderImage>(RenderObject::Type::Image, element, WTF::move(style), styleImage.get());
            image->setIsGeneratedContent();
            image->updateAltText();
            return image;
        }
    }

    switch (style->display().value) {
    case Style::DisplayType::None:
    case Style::DisplayType::Contents:
        return nullptr;
    case Style::DisplayType::InlineFlow:
        if (rendererTypeOverride.contains(ConstructBlockLevelRendererFor::Inline))
            return createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, element, WTF::move(style));
        return createRenderer<RenderBoxModelObject>(RenderObject::Type::Inline, element, WTF::move(style));
    case Style::DisplayType::BlockFlow:
    case Style::DisplayType::BlockFlowRoot:
    case Style::DisplayType::InlineFlowRoot:
        return createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, element, WTF::move(style));
    case Style::DisplayType::BlockFlowListItem:
        if (rendererTypeOverride.contains(ConstructBlockLevelRendererFor::ListItem))
            return createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, element, WTF::move(style));
        return createRenderer<RenderListItem>(element, WTF::move(style));
    case Style::DisplayType::BlockFlex:
    case Style::DisplayType::InlineFlex:
        return createRenderer<RenderFlexibleBox>(RenderObject::Type::FlexibleBox, element, WTF::move(style));
    case Style::DisplayType::BlockGrid:
    case Style::DisplayType::InlineGrid:
    case Style::DisplayType::BlockGridLanes:
    case Style::DisplayType::InlineGridLanes:
        return createRenderer<RenderGrid>(element, WTF::move(style));
    case Style::DisplayType::BlockDeprecatedFlex:
    case Style::DisplayType::InlineDeprecatedFlex:
        if (rendererTypeOverride.contains(ConstructBlockLevelRendererFor::DeprecatedFlexBox))
            return createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, element, WTF::move(style));
        return createRenderer<RenderDeprecatedFlexibleBox>(element, WTF::move(style));
    case Style::DisplayType::RubyBase:
        return createRenderer<RenderBoxModelObject>(RenderObject::Type::Inline, element, WTF::move(style));
    case Style::DisplayType::RubyText:
        return createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, element, WTF::move(style));
    case Style::DisplayType::InlineRuby:
        return createRenderer<RenderBoxModelObject>(RenderObject::Type::Inline, element, WTF::move(style));
    case Style::DisplayType::BlockRuby:
        return createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, element, WTF::move(style));

    default: {
        if (style->display().isTableOrTablePart() && rendererTypeOverride.contains(ConstructBlockLevelRendererFor::TableOrTablePart))
            return createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, element, WTF::move(style));

        switch (style->display().value) {
        case Style::DisplayType::BlockTable:
        case Style::DisplayType::InlineTable:
            return createRenderer<RenderTable>(RenderObject::Type::Table, element, WTF::move(style));
        case Style::DisplayType::TableCell:
            return createRenderer<RenderTableCell>(element, WTF::move(style));
        case Style::DisplayType::TableCaption:
            return createRenderer<RenderTableCaption>(element, WTF::move(style));
        case Style::DisplayType::TableRowGroup:
        case Style::DisplayType::TableHeaderGroup:
        case Style::DisplayType::TableFooterGroup:
            return createRenderer<RenderTableSection>(element, WTF::move(style));
        case Style::DisplayType::TableRow:
            return createRenderer<RenderTableRow>(element, WTF::move(style));
        case Style::DisplayType::TableColumnGroup:
        case Style::DisplayType::TableColumn:
            return createRenderer<RenderTableCol>(element, WTF::move(style));
        default:
            break;
        }
        break;
    }
    }
    ASSERT_NOT_REACHED();
    return nullptr;
}

const Style::ComputedStyle& RenderElement::firstLineStyle() const
{
    // FIXME: It would be better to just set anonymous block first-line styles correctly.
    if (isAnonymousBlock()) {
        if (!previousInFlowSibling()) {
            if (auto* firstLineStyle = parent()->style().pseudoElementStyle({ PseudoElementType::FirstLine }))
                return *firstLineStyle;
        }
        return style();
    }

    if (auto* firstLineStyle = style().pseudoElementStyle({ PseudoElementType::FirstLine }))
        return *firstLineStyle;

    return style();
}

Style::Difference RenderElement::adjustStyleDifference(Style::Difference diff) const
{
    auto canRecomputeOverflowWithoutLayout = [&] {
        // Nothing under an SVG root runs simplified layout.
        if (!isRenderOrLegacyRenderSVGRoot() && (isSVGLayerAwareRenderer() || isRenderSVGBlock() || isLegacyRenderSVGModelObject()))
            return false;
        // An out-of-flow box reaches its new position through simplified layout's movement only path.
        if (isOutOfFlowPositioned())
            return false;
        // RenderTextControlSingleLine::layout() mutates the inner renderers' style heights and resets them on
        // the next pass, so its geometry depends on how many times it has run. Keep the full layout it has
        // always had rather than make its 1px rounding depend on this optimization.
        if (isRenderTextControl())
            return false;
        // Let's still trigger layout on content with legacy line layout.
        if (isInlineBox() && !LayoutIntegration::LineLayout::containing(*this))
            return false;
        return true;
    };
    if (diff.result == Style::DifferenceResult::Overflow && !canRecomputeOverflowWithoutLayout())
        diff.result = Style::DifferenceResult::Layout;

    // If transform changed, and we are not composited, need to do a layout. A composited layer only
    // needs its ancestors' overflow updated (see setNeedsLayoutForStyleDifference()).
    if (diff.contextSensitiveProperties & Style::DifferenceContextSensitiveProperty::Transform) {
        if (!hasLayer() || !downcast<RenderLayerModelObject>(*this).layer()->isComposited()) {
            if (!hasLayer())
                diff.result = std::max(diff.result, Style::DifferenceResult::Layout);
            else {
                // We need to set at least Overflow, but if OutOfFlowMovementOnly is already set
                // then we actually need OverflowAndOutOfFlowMovement.
                diff.result = std::max(diff.result, (diff.result == Style::DifferenceResult::LayoutOutOfFlowMovementOnly) ? Style::DifferenceResult::OverflowAndOutOfFlowMovement : Style::DifferenceResult::Overflow);
            }
        } else
            diff.result = std::max(diff.result, Style::DifferenceResult::RecompositeLayer);
    }

    if (diff.contextSensitiveProperties & Style::DifferenceContextSensitiveProperty::Opacity) {
        if (!hasLayer() || !downcast<RenderLayerModelObject>(*this).layer()->isComposited())
            diff.result = std::max(diff.result, Style::DifferenceResult::RepaintLayer);
        else
            diff.result = std::max(diff.result, Style::DifferenceResult::RecompositeLayer);
    }

    if (diff.contextSensitiveProperties & Style::DifferenceContextSensitiveProperty::ClipPath) {
        if (hasLayer() && protect(downcast<RenderLayerModelObject>(*this).layer())->willCompositeClipPath())
            diff.result = std::max(diff.result, Style::DifferenceResult::RecompositeLayer);
        else
            diff.result = std::max(diff.result, Style::DifferenceResult::Repaint);
    }
    
    if (diff.contextSensitiveProperties & Style::DifferenceContextSensitiveProperty::WillChange) {
        if (style().willChange().canTriggerCompositing())
            diff.result = std::max(diff.result, Style::DifferenceResult::RecompositeLayer);
    }
    
    if ((diff.contextSensitiveProperties & Style::DifferenceContextSensitiveProperty::Filter) && hasLayer()) {
        CheckedRef layer = *downcast<RenderLayerModelObject>(*this).layer();
        if (!layer->isComposited() || layer->shouldPaintWithFilters())
            diff.result = std::max(diff.result, Style::DifferenceResult::RepaintLayer);
        else
            diff.result = std::max(diff.result, Style::DifferenceResult::RecompositeLayer);
    }

    if (isHTMLMarquee())
        diff.result = std::max(diff.result, Style::DifferenceResult::Layout);

    // The answer to requiresLayer() for plugins, iframes, and canvas can change without the actual
    // style changing, since it depends on whether we decide to composite these elements. When the
    // layer status of one of these elements changes, we need to force a layout.
    if (diff < Style::DifferenceResult::Layout) {
        if (auto* modelObject = dynamicDowncast<RenderLayerModelObject>(*this)) {
            if (hasLayer() != modelObject->requiresLayer())
                diff.result = Style::DifferenceResult::Layout;
        }
    }

    // If we have no layer(), just treat a RepaintLayer hint as a normal Repaint.
    if (diff == Style::DifferenceResult::RepaintLayer && !hasLayer())
        diff.result = Style::DifferenceResult::Repaint;

    return diff;
}

static inline bool hasNonWhitespaceTextContent(const RenderElement& renderer)
{
    if (!renderer.childrenInline())
        return false;

    if (auto* blockContainer = dynamicDowncast<RenderBlockFlow>(renderer)) {
        for (InlineWalker walker(*blockContainer); !walker.atEnd(); walker.advance()) {
            if (auto* textRenderer = dynamicDowncast<RenderText>(*walker.current()); textRenderer && !textRenderer->containsOnlyCollapsibleWhitespace())
                return true;
        }
        return false;
    }

    for (auto& textRenderer : childrenOfType<RenderText>(renderer)) {
        if (!textRenderer.containsOnlyCollapsibleWhitespace())
            return true;
    }
    return false;
}

inline bool RenderElement::shouldRepaintForStyleDifference(Style::Difference diff) const
{
    if (diff == Style::DifferenceResult::Repaint)
        return true;

    if (diff == Style::DifferenceResult::RepaintIfText) {
        if (hasNonWhitespaceTextContent(*this))
            return true;
        for (auto& blockChild : childrenOfType<RenderBlock>(*this)) {
            if (blockChild.isAnonymousBlock() && hasNonWhitespaceTextContent(blockChild))
                return true;
        }
    }

    return false;
}

static void forEachRegisteredImageInStyle(const Style::ComputedStyle& style, NOESCAPE const auto& function)
{
    auto callFunction = [&](RefPtr<Style::Image> image) {
        if (image)
            function(*image);
    };

    for (auto& backgroundLayer : style.backgroundLayers().usedValues())
        callFunction(backgroundLayer.image().tryStyleImage());
    for (auto& maskLayer : style.maskLayers().usedValues())
        callFunction(maskLayer.image().tryStyleImage());
    callFunction(style.borderImageSource().tryStyleImage());
    callFunction(style.maskBorderSource().tryStyleImage());
    callFunction(style.shapeOutside().tryStyleImage());
}

void RenderElement::forEachStyleImage(NOESCAPE const ScopedLambda<void(Style::Image&)>& function)
{
    CheckedRef style = this->style();
    forEachRegisteredImageInStyle(style, function);
    if (CheckedPtr firstLineStyle = style->pseudoElementStyle({ PseudoElementType::FirstLine }))
        forEachRegisteredImageInStyle(*firstLineStyle, function);
}

template<typename FillLayers> void RenderElement::updateFillImages(const FillLayers* oldLayers, const FillLayers* newLayers)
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

    auto isRegisteredWithNewFillImages = [&]() -> bool {
        if (!newLayers)
            return true;
        for (auto& layer : newLayers->usedValues()) {
            if (RefPtr image = layer.image().tryStyleImage(); image && !image->hasClient(styleImageClient()))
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
                image->addClient(protect(styleImageClient()));
                if (!oldLayersHaveEqualImage(*image))
                    didStartShowingImage(*image);
            }
        }
    }
    if (oldLayers) {
        for (auto& layer : oldLayers->usedValues()) {
            if (RefPtr image = layer.image().tryStyleImage())
                image->removeClient(protect(styleImageClient()));
        }
    }
}

void RenderElement::updateImage(Style::Image* oldImage, Style::Image* newImage)
{
    if (oldImage == newImage)
        return;
    if (oldImage)
        oldImage->removeClient(protect(styleImageClient()));
    if (newImage) {
        newImage->addClient(protect(styleImageClient()));
        if (!oldImage || *oldImage != *newImage)
            didStartShowingImage(*newImage);
    }
}

void RenderElement::didStartShowingImage(const Style::Image& image)
{
    image.sendInitialNotifications(protect(styleImageClient()), image);
}

void RenderElement::updateShapeImage(const Style::ShapeOutside* oldShapeValue, const Style::ShapeOutside* newShapeValue)
{
    if (oldShapeValue || newShapeValue)
        updateImage(oldShapeValue ? oldShapeValue->tryStyleImage().get() : nullptr, newShapeValue ? newShapeValue->tryStyleImage().get() : nullptr);
}

bool RenderElement::repaintBeforeStyleChange(Style::Difference diff, const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    auto repaintOverflowIfBoxStartsClipping = [&] {
        CheckedPtr box = dynamicDowncast<RenderBox>(*this);
        if (!box || box->hasNonVisibleOverflow() || !box->hasRenderOverflow())
            return;
        if (!RenderBox::computeHasNonVisibleOverflow(*box, newStyle))
            return;
        // Overflow changes have to result in immediate repaints of the entire layout overflow area because
        // repaints issued by removal of descendants get clipped using the updated style when they shouldn't.
        issueRepaint(box->visualOverflowRect(), ClipRepaintToLayer::Yes, ForceRepaint::Yes);
        issueRepaint(box->layoutOverflowRect(), ClipRepaintToLayer::Yes, ForceRepaint::Yes);
    };
    repaintOverflowIfBoxStartsClipping();

    enum class RequiredRepaint { None, RendererOnly, RendererAndDescendantsRenderersWithLayers };
    auto shouldRepaintBeforeStyleChange = [&]() -> RequiredRepaint {
        if (!parent()) {
            // Can't resolve absolute coordinates.
            return RequiredRepaint::None;
        }

        if (is<RenderLayerModelObject>(this) && hasLayer()) {
            if (diff == Style::DifferenceResult::RepaintLayer)
                return RequiredRepaint::RendererAndDescendantsRenderersWithLayers;

            if (diff == Style::DifferenceResult::Layout || diff == Style::DifferenceResult::Overflow) {
                // Certain style changes require layer repaint, since the layer could end up being destroyed.
                auto layerMayGetDestroyed = oldStyle.position() != newStyle.position()
                    || oldStyle.usedZIndex() != newStyle.usedZIndex()
                    || oldStyle.clip() != newStyle.clip()
                    || oldStyle.clip().isAuto() != newStyle.clip().isAuto()
                    || oldStyle.opacity().isOpaque() != newStyle.opacity().isOpaque()
                    || (!oldStyle.transform().isNone() || !oldStyle.offsetPath().isNone()) != (!newStyle.transform().isNone() || !newStyle.offsetPath().isNone())
                    || oldStyle.filter().isNone() != newStyle.filter().isNone();
                if (layerMayGetDestroyed)
                    return RequiredRepaint::RendererAndDescendantsRenderersWithLayers;
            }
        }

        if (shouldRepaintForStyleDifference(diff))
            return RequiredRepaint::RendererOnly;

        if (diff == Style::DifferenceResult::Overflow && !diff.contextSensitiveProperties.contains(Style::DifferenceContextSensitiveProperty::Transform))
            return RequiredRepaint::RendererOnly;

        auto deviceScaleFactor = document().deviceScaleFactor();
        if (Style::effectiveOutlineSize(newStyle, newStyle.usedZoomForLength(), deviceScaleFactor) < Style::effectiveOutlineSize(oldStyle, oldStyle.usedZoomForLength(), deviceScaleFactor))
            return RequiredRepaint::RendererOnly;

        if (auto* modelObject = dynamicDowncast<RenderLayerModelObject>(*this)) {
            // If we don't have a layer yet, but we are going to get one because of transform or opacity, then we need to repaint the old position of the object.
            bool hasLayer = modelObject->hasLayer();
            bool willHaveLayer = !newStyle.usedZIndex().isAuto();
            if (!hasLayer && willHaveLayer)
                return RequiredRepaint::RendererOnly;
        }

        // Note that RenderObject::setNeedsLayout issues setLayerNeedsFullRepaint on renderers with layers.
        if (is<RenderBox>(*this)) {
            if (oldStyle.position() != newStyle.position() && oldStyle.position() == PositionType::Static) {
                ASSERT(diff == Style::DifferenceResult::Layout);
                return RequiredRepaint::RendererOnly;
            }

            auto willBecomeHiddenSkippedContent =  newStyle.usedContentVisibility() == ContentVisibility::Hidden && oldStyle.usedContentVisibility() != ContentVisibility::Hidden && visibilityIncludingForceHidden(oldStyle) == Visibility::Visible;
            if (willBecomeHiddenSkippedContent) {
                ASSERT(diff == Style::DifferenceResult::Layout);
                return RequiredRepaint::RendererOnly;
            }
        }

        if (diff > Style::DifferenceResult::RepaintLayer && visibilityIncludingForceHidden(oldStyle) != visibilityIncludingForceHidden(newStyle)) {
            if (auto* enclosingLayer = this->enclosingLayer()) {
                bool rendererWillBeHidden = visibilityIncludingForceHidden(newStyle) != Visibility::Visible;
                if (rendererWillBeHidden && enclosingLayer->hasVisibleContent() && (this == &enclosingLayer->renderer() || enclosingLayer->renderer().usedStyle().visibility() != UsedVisibility::Visible))
                    return RequiredRepaint::RendererOnly;
            }
        }

        if (diff == Style::DifferenceResult::Layout && parent()->writingMode().isBlockFlipped()) {
            // FIXME: Repaint during (after) layout is currently broken for flipped writing modes in block direction (mostly affecting vertical-rl) (see webkit.org/b/70762)
            // This repaint call here ensures we invalidate at least the current rect which should cover the non-moving type of cases.
            return RequiredRepaint::RendererOnly;
        }

        return RequiredRepaint::None;
    }();

    if (shouldRepaintBeforeStyleChange == RequiredRepaint::RendererAndDescendantsRenderersWithLayers) {
        ASSERT(hasLayer());
        protect(downcast<RenderLayerModelObject>(*this).layer())->repaintIncludingDescendants();
        return true;
    }

    if (shouldRepaintBeforeStyleChange == RequiredRepaint::RendererOnly) {
        if (isOutOfFlowPositioned() && downcast<RenderLayerModelObject>(*this).layer()->isSelfPaintingLayer()) {
            if (visibilityIncludingForceHidden(oldStyle) == Visibility::Hidden) {
                // Repaint on hidden renderer is a no-op.
                return false;
            }
            if (auto cachedClippedOverflowRect = downcast<RenderLayerModelObject>(*this).layer()->cachedClippedOverflowRect()) {
                repaintUsingContainer(containerForRepaint().renderer.get(), *cachedClippedOverflowRect);
                return true;
            }
        }
        repaint();
        return true;
    }

    return false;
}

void RenderElement::initializeStyle()
{
    Style::loadPendingResources(protect(style()), protect(document()), protect(element()).get());

    styleWillChange(Style::DifferenceResult::NewStyle, protect(style()));
    m_hasInitializedStyle = true;
    LayoutIntegration::BoxTreeUpdater::updateFirstLineStyleState(*this);
    styleDidChange(Style::DifferenceResult::NewStyle, nullptr);
    updateAnonymousChildrenStyle(nullptr);

    // We shouldn't have any text children that would need styleDidChange at this point.
    ASSERT(!childrenOfType<RenderText>(*this).first());

    // It would be nice to assert that !parent() here, but some RenderLayer subrenderers
    // have their parent set before getting a call to initializeStyle() :|

    if (auto styleable = Styleable::fromRenderer(*this))
        setCapturedInViewTransition(styleable->capturedInViewTransition());
}

#if !LOG_DISABLED
static void logStyleDifference(const RenderElement& renderer, const Style::ComputedStyle& style1, const Style::ComputedStyle& style2, Style::Difference diff)
{
    if (LogStyle.state != WTFLogChannelState::On)
        return;

    TextStream diffStream(TextStream::LineMode::MultipleLine, TextStream::Formatting::NumberRespectingIntegers);
    diffStream.increaseIndent(2);
    Style::dumpDifferences(diffStream, style1, style2);
    if (!diffStream.isEmpty())
        LOG_WITH_STREAM(Style, stream << renderer << " " << diff << ":\n" << diffStream.release());
}
#endif

UniqueRef<Style::ComputedStyle> RenderElement::setStyle(UniqueRef<Style::ComputedStyle>&& style, Style::DifferenceResult minimalStyleDifference)
{
    // FIXME: Should change RenderView so it can use initializeStyle too.
    // If we do that, we can assert m_hasInitializedStyle unconditionally,
    // and remove the check of m_hasInitializedStyle below too.
    ASSERT(m_hasInitializedStyle || isRenderView());

    auto diff = Style::Difference { };
    if (m_hasInitializedStyle) {
        diff = Style::difference(protect(this->style()), style);
#if !LOG_DISABLED
        logStyleDifference(*this, this->style(), style, diff);
#endif
    }

    diff.result = std::max(diff.result, minimalStyleDifference);
    diff = adjustStyleDifference(diff);

    Style::loadPendingResources(style, protect(document()), protect(element()).get());

    auto didRepaint = repaintBeforeStyleChange(diff, protect(this->style()), style);
    styleWillChange(diff, style);
    auto oldStyle = mutableStyle().replace(WTF::move(style));
    bool detachedFromParent = !parent();
    // Also on equal style changes, since the first-line style of an inline box can change with them. Text reads it below.
    LayoutIntegration::BoxTreeUpdater::updateFirstLineStyleState(*this);

    // Text renderers inherit from their parent.
    bool hasTextChildren = false;
    for (CheckedRef child : childrenOfType<RenderText>(*this)) {
        child->inheritStyleFromParent();
        hasTextChildren = true;
    }

    adjustFragmentedFlowStateOnContainingBlockChangeIfNeeded(oldStyle, protect(this->style()));

    styleDidChange(diff, &oldStyle);
    updateAnonymousChildrenStyle(&oldStyle);

    if (hasTextChildren) {
        // The old style has the old inherited values of the text.
        for (CheckedRef child : childrenOfType<RenderText>(*this)) {
            if (!child->inheritsStyleFromDisplayContentsParent())
                child->styleDidChange(diff, &oldStyle);
        }
    }

    // FIXME: |this| might be destroyed here. This can currently happen for a RenderTextFragment when
    // its first-letter block gets an update in RenderTextFragment::styleDidChange. For RenderTextFragment(s),
    // we will safely bail out with the detachedFromParent flag. We might want to broaden this condition
    // in the future as we move renderer changes out of layout and into style changes.
    if (detachedFromParent)
        return oldStyle;

    // Now that the layer (if any) has been updated, we need to adjust the diff again,
    // check whether we should layout now, and decide if we need to repaint.
    auto updatedDiff = adjustStyleDifference(diff);

    if (diff <= Style::DifferenceResult::LayoutOutOfFlowMovementOnly)
        setNeedsLayoutForStyleDifference(updatedDiff, &oldStyle);

    if (!didRepaint && (updatedDiff.result == Style::DifferenceResult::RepaintLayer || shouldRepaintForStyleDifference(updatedDiff))) {
        // Do a repaint with the new style now, e.g., for example if we go from
        // not having an outline to having an outline.
        repaint();
    }

    return oldStyle;
}

void RenderElement::didAttachChild(RenderObject& child, RenderObject*)
{
    if (CheckedPtr textRenderer = dynamicDowncast<RenderText>(child))
        textRenderer->styleDidChange(Style::DifferenceResult::Equal, nullptr);

    // The following only applies to the legacy SVG engine -- LBSE always creates layers
    // independent of the position in the render tree, see comment in layerCreationAllowedForSubtree().

    // SVG creates renderers for <g display="none">, as SVG requires children of hidden
    // <g>s to have renderers - at least that's how our implementation works. Consider:
    // <g display="none"><foreignObject><body style="position: relative">FOO...
    // - requiresLayer() would return true for the <body>, creating a new RenderLayer
    // - when the document is painted, both layers are painted. The <body> layer doesn't
    //   know that it's inside a "hidden SVG subtree", and thus paints, even if it shouldn't.
    // To avoid the problem alltogether, detect early if we're inside a hidden SVG subtree
    // and stop creating layers at all for these cases - they're not used anyways.
    if (child.hasLayer() && !layerCreationAllowedForSubtree())
        protect(downcast<RenderLayerModelObject>(child).layer())->removeOnlyThisLayer();
}

RenderObject* RenderElement::attachRendererInternal(RenderPtr<RenderObject> child, RenderObject* beforeChild)
{
    document().incRenderTreeVersion();
    child->setParent(this);
    if (CheckedPtr textChild = dynamicDowncast<RenderText>(*child))
        textChild->inheritStyleFromParent();
    else if (CheckedPtr element = dynamicDowncast<RenderElement>(*child); element && element->isAnonymousBlock()) {
        // An anonymous block uses the first-line style of its parent.
        LayoutIntegration::BoxTreeUpdater::updateFirstLineStyleState(*element);
    }

    if (m_firstChild == beforeChild)
        m_firstChild = child.get();

    if (beforeChild) {
        CheckedPtr previousSibling = beforeChild->previousSibling();
        if (previousSibling)
            previousSibling->setNextSibling(child.get());
        child->setPreviousSibling(previousSibling.get());
        child->setNextSibling(beforeChild);
        beforeChild->setPreviousSibling(child.get());
        return child.release();
    }
    {
        CheckedPtr lastChild = m_lastChild.get();
        if (lastChild)
            lastChild->setNextSibling(child.get());
        child->setPreviousSibling(lastChild.get());
    }
    m_lastChild = child.get();
    return child.release();
}

RenderPtr<RenderObject> RenderElement::detachRendererInternal(RenderObject& renderer)
{
    document().incRenderTreeVersion();
    CheckedPtr parent = renderer.parent();
    ASSERT(parent);
    CheckedPtr nextSibling = renderer.nextSibling();

    if (auto* previousSibling = renderer.previousSibling())
        previousSibling->setNextSibling(nextSibling.get());
    if (nextSibling)
        nextSibling->setPreviousSibling(renderer.previousSibling());

    if (parent->firstChild() == &renderer)
        parent->m_firstChild = nextSibling.get();
    if (parent->lastChild() == &renderer)
        parent->m_lastChild = renderer.previousSibling();

    renderer.setPreviousSibling(nullptr);
    renderer.setNextSibling(nullptr);
    renderer.setParent(nullptr);
    return RenderPtr<RenderObject>(&renderer);
}

void RenderElement::setMayHaveLayerInSubtreeIncludingAncestors()
{
    m_mayHaveLayerInSubtree = true;
    for (auto* renderer = parent(); renderer && !renderer->m_mayHaveLayerInSubtree; renderer = renderer->parent())
        renderer->m_mayHaveLayerInSubtree = true;
}

void RenderElement::setMayHaveNonScalingStrokeInSubtreeIncludingAncestors()
{
    m_mayHaveNonScalingStrokeInSubtree = true;

    for (auto* renderer = parent(); renderer && !renderer->isRenderSVGRoot() && !renderer->m_mayHaveNonScalingStrokeInSubtree; renderer = renderer->parent())
        renderer->m_mayHaveNonScalingStrokeInSubtree = true;
}

NODELETE static RenderLayer* findNextLayer(const RenderElement& currRenderer, const RenderLayer& parentLayer, const RenderObject* siblingToTraverseFrom, bool checkParent = true)
{
    // Step 1: If our layer is a child of the desired parent, then return our layer.
    SUPPRESS_UNCOUNTED_LOCAL auto* ourLayer = currRenderer.hasLayer() ? downcast<RenderLayerModelObject>(currRenderer).layer() : nullptr;
    if (ourLayer && ourLayer->parent() == &parentLayer)
        return ourLayer;

    // Step 2: If we don't have a layer, or our layer is the desired parent, then descend
    // into our siblings trying to find the next layer whose parent is the desired parent.
    if (!ourLayer || ourLayer == &parentLayer) {
        for (auto* child = siblingToTraverseFrom ? siblingToTraverseFrom->nextSibling() : currRenderer.firstChild(); child; child = child->nextSibling()) {
            auto* element = dynamicDowncast<RenderElement>(*child);
            if (!element || !element->mayHaveLayerInSubtree())
                continue;
            if (auto* nextLayer = findNextLayer(*element, parentLayer, nullptr, false))
                return nextLayer;
        }
    }

    // Step 3: If our layer is the desired parent layer, then we're finished. We didn't
    // find anything.
    if (ourLayer == &parentLayer)
        return nullptr;

    // Step 4: If |checkParent| is set, climb up to our parent and check its siblings that
    // follow us to see if we can locate a layer.
    if (checkParent && currRenderer.parent())
        SUPPRESS_UNCOUNTED_ARG return findNextLayer(*currRenderer.parent(), parentLayer, &currRenderer, true);

    return nullptr;
}

static RenderLayer* layerNextSiblingRespectingTopLayer(const RenderElement& renderer, const RenderLayer& parentLayer)
{
    ASSERT_IMPLIES(isInTopLayerOrBackdrop(renderer.style(), renderer.element()), renderer.hasLayer());

    if (auto* layerModelObject = dynamicDowncast<RenderLayerModelObject>(renderer); layerModelObject && isInTopLayerOrBackdrop(renderer.style(), renderer.element())) {
        ASSERT(layerModelObject->hasLayer());
        auto topLayerLayers = RenderLayer::topLayerRenderLayers(protect(renderer.view()));
        auto layerIndex = topLayerLayers.find(layerModelObject->layer());
        if (layerIndex != notFound && layerIndex < topLayerLayers.size() - 1)
            return topLayerLayers[layerIndex + 1];

        return nullptr;
    }

    return findNextLayer(*renderer.parent(), parentLayer, &renderer);
}

static void addLayers(const RenderElement& insertedRenderer, RenderElement& currentRenderer, RenderLayer& parentLayer)
{
    if (currentRenderer.hasLayer()) {
        CheckedPtr layerToUse = &parentLayer;
        if (isInTopLayerOrBackdrop(currentRenderer.style(), currentRenderer.element())) {
            // The special handling of a toplayer/backdrop content may result in trying to insert the associated
            // layer twice as we connect subtrees.
            if (auto* parentLayer = downcast<RenderLayerModelObject>(currentRenderer).layer()->parent()) {
                ASSERT_UNUSED(parentLayer, parentLayer == currentRenderer.view().layer());
                return;
            }
            layerToUse = insertedRenderer.view().layer();
        }
        CheckedPtr beforeChild = layerNextSiblingRespectingTopLayer(insertedRenderer, *layerToUse);
        layerToUse->addChild(*protect(downcast<RenderLayerModelObject>(currentRenderer).layer()), beforeChild.get());
        return;
    }

    for (CheckedRef child : childrenOfType<RenderElement>(currentRenderer)) {
        if (!child->mayHaveLayerInSubtree())
            continue;
        addLayers(insertedRenderer, child, parentLayer);
    }
}

void RenderElement::removeLayers()
{
    CheckedPtr parentLayer = layerParent();
    if (!parentLayer)
        return;

    if (hasLayer()) {
        parentLayer->removeChild(*protect(downcast<RenderLayerModelObject>(*this).layer()));
        return;
    }

    for (CheckedRef child : childrenOfType<RenderElement>(*this)) {
        if (!child->mayHaveLayerInSubtree())
            continue;
        child->removeLayers();
    }
}

void RenderElement::moveLayers(RenderLayer& newParent)
{
    if (hasLayer()) {
        if (isInTopLayerOrBackdrop(style(), element()))
            return;
        CheckedPtr layer = downcast<RenderLayerModelObject>(*this).layer();
        if (CheckedPtr layerParent = layer->parent())
            layerParent->removeChild(*layer);
        newParent.addChild(*layer);
        return;
    }

    for (CheckedRef child : childrenOfType<RenderElement>(*this)) {
        if (!child->mayHaveLayerInSubtree())
            continue;
        child->moveLayers(newParent);
    }
}

RenderLayer* RenderElement::layerParent() const
{
    ASSERT_IMPLIES(isInTopLayerOrBackdrop(style(), element()), hasLayer());

    if (hasLayer() && isInTopLayerOrBackdrop(style(), element()))
        return view().layer();

    return parent()->enclosingLayer();
}

// This answers the question "if this renderer had a layer, what would its next sibling layer be".
RenderLayer* RenderElement::layerNextSibling(RenderLayer& parentLayer) const
{
    return WebCore::layerNextSiblingRespectingTopLayer(*this, parentLayer);
}

bool RenderElement::layerCreationAllowedForSubtree() const
{
    // In LBSE layers are always created regardless of there position in the render tree.
    // Consider the SVG document fragment: "<defs><mask><rect transform="scale(2)".../>"
    // To paint the <rect> into the mask image, the rect needs to be transformed -
    // which is handled via RenderLayer in LBSE, unlike as in the legacy engine where no
    // layers are involved for any SVG painting features. In the legacy engine we could
    // simply omit the layer creation for any children of a <defs> element (or in general
    // any "hidden container"). For LBSE layers are needed for painting, even if a
    // RenderSVGHiddenContainer is in the render tree ancestor chain -- however they are
    // never painted directly, only indirectly through the "LegacyRenderSVGResourceContainer
    // elements (such as LegacyRenderSVGResourceClipper, RenderSVGResourceMasker, etc.)
    if (document().settings().layerBasedSVGEngineEnabled())
        return true;

    RenderElement* parentRenderer = parent();
    while (parentRenderer) {
        if (parentRenderer->isLegacyRenderSVGHiddenContainer())
            return false;
        parentRenderer = parentRenderer->parent();
    }

    return true;
}

void RenderElement::updateAnonymousChildrenStyle(const Style::ComputedStyle* oldStyle)
{
    if (isRenderTable() || isRenderTableSection() || isRenderTableRow())
        propagateStyleToAnonymousChildren(StylePropagationType::AllChildren);
    else if (is<RenderBlock>(*this) || isInlineBox())
        propagateStyleToAnonymousChildren(StylePropagationType::BlockAndRubyChildren);

    if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*this); blockFlow && blockFlow->multiColumnFlow())
        blockFlow->updateStylesForColumnChildren(oldStyle);
}

void RenderElement::propagateStyleToAnonymousChildren(StylePropagationType propagationType)
{
    // FIXME: We could save this call when the change only affected non-inherited properties.
    CheckedRef parentStyle = style();
    for (CheckedRef elementChild : childrenOfType<RenderElement>(*this)) {
        if (!elementChild->isAnonymous() || elementChild->style().pseudoElementType() || elementChild->isViewTransitionContainingBlock())
            continue;

        auto display = elementChild->style().display();
        bool isBlockOrRuby = is<RenderBlock>(elementChild.get()) || display == Style::DisplayType::InlineRuby || display == Style::DisplayType::RubyBase;
        if (propagationType == StylePropagationType::BlockAndRubyChildren && !isBlockOrRuby)
            continue;

        // RenderFragmentedFlows are updated through the RenderView::styleDidChange function.
        if (is<RenderFragmentedFlow>(elementChild.get()))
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

        updateAnonymousChildStyle(newStyle);
        
        elementChild->setStyle(WTF::move(newStyle));
    }
}

static inline bool rendererHasBackground(const RenderElement* renderer)
{
    return renderer && renderer->hasBackground();
}

void RenderElement::styleWillChange(Style::Difference diff, const Style::ComputedStyle& newStyle)
{
    ASSERT(settings().shouldAllowUserInstalledFonts() || newStyle.fontDescription().shouldAllowUserInstalledFonts() == AllowUserInstalledFonts::No);

    CheckedPtr oldStyle = hasInitializedStyle() ? &style() : nullptr;

    auto updateContentVisibilityDocumentStateIfNeeded = [&] () {
        if (!element())
            return;
        bool contentVisibilityChanged = oldStyle && oldStyle->contentVisibility() != newStyle.contentVisibility();
        if (contentVisibilityChanged) {
            if (oldStyle->contentVisibility() == ContentVisibility::Auto)
                ContentVisibilityDocumentState::unobserve(*protect(element()));
            auto wasSkippedContent = oldStyle->contentVisibility() == ContentVisibility::Hidden ? IsSkippedContent::Yes : IsSkippedContent::No;
            auto isSkippedContent = newStyle.contentVisibility() == ContentVisibility::Hidden ? IsSkippedContent::Yes : IsSkippedContent::No;
            ContentVisibilityDocumentState::updateAnimations(protect(*element()), wasSkippedContent, isSkippedContent);
        }
        if ((contentVisibilityChanged || !oldStyle) && newStyle.contentVisibility() == ContentVisibility::Auto)
            ContentVisibilityDocumentState::observe(*protect(element()));
    };

    if (oldStyle) {
        if (diff >= Style::DifferenceResult::Repaint) {
            // FIXME: It is highly unlikely that a style mutation has effect on both the formatting context the box lives in
            // and the one it establishes but calling only one would require to come up with a list of properties that only affects one or the other.
            if (auto* inlineFormattingContextRoot = dynamicDowncast<RenderBlockFlow>(*this)) {
                if (CheckedPtr inlineLayout = inlineFormattingContextRoot->inlineLayout())
                    inlineLayout->rootStyleWillChange(*inlineFormattingContextRoot, newStyle);
            }
            if (LayoutIntegration::BoxTreeUpdater::isInLiveFormattingContext(*this)) {
                if (CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(*this))
                    lineLayout->styleWillChange(*this, newStyle, diff);
            }
        }
        // If our z-index changes value or our visibility changes,
        // we need to dirty our stacking context's z-order list.
        bool visibilityChanged = visibilityIncludingForceHidden(style()) != visibilityIncludingForceHidden(newStyle)
            || style().usedZIndex() != newStyle.usedZIndex();

        if (visibilityChanged)
            protect(document())->invalidateRenderingDependentRegions();

        bool inertChanged = style().effectiveInert() != newStyle.effectiveInert();

        if (visibilityChanged || inertChanged) {
            Ref document = this->document();
            if (CheckedPtr cache = document->existingAXObjectCache())
                cache->onInertOrVisibilityChange(*this);
        }

        // Keep layer hierarchy visibility bits up to date if visibility or skipped content state changes.
        if (visibilityIncludingForceHidden(style()) != visibilityIncludingForceHidden(newStyle)) {
            if (auto* layer = enclosingLayer())
                layer->dirtyVisibleContentStatusIncludingAncestors();
        }

        if (style().usedContentVisibility() != newStyle.usedContentVisibility()) {
            if (auto* layer = enclosingLayer())
                layer->dirtyVisibleContentStatus();
        }

        auto needsInvalidateEventRegion = [&] {
            if (style().usedPointerEvents() != newStyle.usedPointerEvents())
                return true;
#if ENABLE(TOUCH_ACTION_REGIONS)
            if (style().usedTouchAction() != newStyle.usedTouchAction())
                return true;
#endif
            if (style().eventListenerRegionTypes() != newStyle.eventListenerRegionTypes())
                return true;
#if ENABLE(EDITABLE_REGION)
            bool wasEditable = style().usedUserModify() != UserModify::ReadOnly;
            bool isEditable = newStyle.usedUserModify() != UserModify::ReadOnly;
            if (wasEditable != isEditable)
                return protect(page())->shouldBuildEditableRegion();
#endif
            return false;
        };

        if (needsInvalidateEventRegion()) {
            // Usually the event region gets updated as a result of paint invalidation. Here we need to request an update explicitly.
            if (CheckedPtr layer = enclosingLayer())
                layer->invalidateEventRegion(RenderLayer::EventRegionInvalidationReason::Style);
        }

        if (isFloating() && style().floating() != newStyle.floating()) {
            // For changes in float styles, we need to conceivably remove ourselves
            // from the float lists.
            downcast<RenderBox>(*this).removeFloatingOrOutOfFlowChildFromBlockLists();
        } else if (isOutOfFlowPositioned() && style().position() != newStyle.position()) {
            // For changes in positioning styles, we need to conceivably remove ourselves
            // from the positioned objects list.
            downcast<RenderBox>(*this).removeFloatingOrOutOfFlowChildFromBlockLists();
        }

        auto invalidateEnclosingFragmentedFlowInfoIfNeeded = [&] {
            if (fragmentedFlowState() == FragmentedFlowState::NotInsideFlow)
                return;
            ASSERT(locateEnclosingFragmentedFlow());
            if (oldStyle->position() == newStyle.position())
                return;
            CheckedPtr newContainingBlock = RenderObject::containingBlockForPositionType(newStyle.position(), *this);
            ASSERT(containingBlock() && newContainingBlock);
            if (containingBlock() == newContainingBlock || !newContainingBlock)
                return;
            if (CheckedPtr enclosingFragmentedFlow = locateEnclosingFragmentedFlow(); enclosingFragmentedFlow && !newContainingBlock->isDescendantOf(enclosingFragmentedFlow.get()))
                enclosingFragmentedFlow->removeFlowChildInfo(*this);
        };
        invalidateEnclosingFragmentedFlowInfoIfNeeded();

        // reset style flags
        if (diff == Style::DifferenceResult::Layout || diff == Style::DifferenceResult::LayoutOutOfFlowMovementOnly) {
            setFloating(false);
            clearPositionedState();
        }

        setHorizontalWritingMode(true);
        setHasVisibleBoxDecorations(false);
        setHasNonVisibleOverflow(false);
        setHasTransformRelatedProperty(false);
        setHasReflection(false);
    }

    updateContentVisibilityDocumentStateIfNeeded();

    bool hadOutline = oldStyle && oldStyle->hasOutline();
    bool hasOutline = newStyle.hasOutline();
    if (hadOutline != hasOutline) {
        if (hasOutline)
            view().incrementRendersWithOutline();
        else
            view().decrementRendersWithOutline();
    }

    bool hadNamedPage = oldStyle && oldStyle->pageName().isCustomIdent();
    bool hasNamedPage = newStyle.pageName().isCustomIdent();
    if (hadNamedPage != hasNamedPage) {
        if (hasNamedPage)
            view().frameView().layoutContext().incrementRenderersWithNamedPage();
        else
            view().frameView().layoutContext().decrementRenderersWithNamedPage();
    }

    bool hadPixelMovingFilter = oldStyle && oldStyle->filter().hasFilterThatMovesPixels();
    bool hasPixelMovingFilter = newStyle.filter().hasFilterThatMovesPixels();
    if (hadPixelMovingFilter != hasPixelMovingFilter) {
        if (hasPixelMovingFilter)
            view().incrementRenderersWithPixelMovingFilter();
        else
            view().decrementRenderersWithPixelMovingFilter();
    }

    bool newStyleSlowScroll = false;
    if (Style::hasImageWithAttachment(newStyle.backgroundLayers(), FillAttachment::FixedBackground) && !settings().fixedBackgroundsPaintRelativeToDocument()) {
        newStyleSlowScroll = true;
        bool drawsRootBackground = isDocumentElementRenderer() || (isBody() && !rendererHasBackground(protect(document().documentElement()->renderer())));
        if (drawsRootBackground && Style::hasEntirelyFixedBackground(newStyle.backgroundLayers()) && protect(view())->compositor().supportsFixedRootBackgroundCompositing())
            newStyleSlowScroll = false;
    }

    if (view().frameView().hasSlowRepaintObject(*this)) {
        if (!newStyleSlowScroll)
            protect(view().frameView())->removeSlowRepaintObject(*this);
    } else if (newStyleSlowScroll)
        protect(view().frameView())->addSlowRepaintObject(*this);

    if (isDocumentElementRenderer() || isBody())
        protect(view().frameView())->updateExtendBackgroundIfNecessary();
}

inline void RenderCounter::rendererStyleChanged(RenderElement& renderer, const Style::ComputedStyle* oldStyle, const Style::ComputedStyle& newStyle)
{
    if ((!oldStyle || oldStyle->usedCounterDirectives().map.isEmpty()) && newStyle.usedCounterDirectives().map.isEmpty())
        return;

    rendererStyleChangedSlowCase(renderer, oldStyle, newStyle);
}

void RenderElement::styleDidChange(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    RefPtr protectedElement = element();
    if (protectedElement && protectedElement->shouldNotifyTextManipulationControllerIfDisplayed() && !isSkippedContent()) {
        protectedElement->clearShouldNotifyTextManipulationControllerIfDisplayed();
        if (CheckedPtr textManipulationController = document().textManipulationControllerIfExists())
            textManipulationController->didAddOrCreateRendererForNode(*protectedElement);
    }

    auto registerImages = [this](const Style::ComputedStyle* style, const Style::ComputedStyle* oldStyle) {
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

    CheckedRef newStyle = style();
    registerImages(newStyle.ptr(), oldStyle);

    // Are there other pseudo-elements that need the resources to be registered?
    registerImages(protect(newStyle->pseudoElementStyle({ PseudoElementType::FirstLine })), oldStyle ? protect(oldStyle->pseudoElementStyle({ PseudoElementType::FirstLine })) : nullptr);

    SVGRenderSupport::styleChanged(*this, oldStyle);

    if (diff >= Style::DifferenceResult::Repaint) {
        updateReferencedSVGResources();
        if (oldStyle && diff <= Style::DifferenceResult::RepaintLayer)
            repaintClientsOfReferencedSVGResources();
    }

    if (!parent())
        return;

    // When effective style containment changes, quote and counter scoping
    // boundaries change, so all quotes and the counter tree need to be recalculated.
    if (oldStyle && element()) {
        bool oldAppliesStyleContainment = Style::ContainmentChecker { *oldStyle, *element() }.shouldApplyStyleContainment();
        if (oldAppliesStyleContainment != shouldApplyStyleContainment()) {
            view().setHasQuotesNeedingUpdate(true);
            view().setHasCounterTreeNeedingUpdate(true);
        }
    }

    if (diff == Style::DifferenceResult::Layout || diff == Style::DifferenceResult::Overflow) {
        RenderCounter::rendererStyleChanged(*this, oldStyle, newStyle);

        // If the object already needs layout, then setNeedsLayout won't do
        // any work. But if the containing block has changed, then we may need
        // to mark the new containing blocks for layout. The change that can
        // directly affect the containing block of this object is a change to
        // the position style.
        if (needsLayout() && oldStyle && oldStyle->position() != style().position())
            scheduleLayout(protect(markContainingBlocksForLayout()));
    }

    setNeedsLayoutForStyleDifference(diff, oldStyle);

    // In paginated layout, descendants with page auto use this page value, and their break points are checked when their parent lays out.
    if (oldStyle && oldStyle->pageName() != style().pageName() && document().paginated()) {
        for (CheckedRef descendant : descendantsOfType<RenderBox>(*this))
            descendant->setNeedsLayout(MarkingBehavior::OnlyThis);
    }

    if (isOutOfFlowPositioned() && oldStyle && oldStyle->originalDisplay().isBlockType() != style().originalDisplay().isBlockType()) {
        if (CheckedPtr ancestor = RenderObject::containingBlockForPositionType(PositionType::Static, *this)) {
            ancestor->setNeedsLayout();
            ancestor->setOutOfFlowChildNeedsStaticPositionLayout();
        }
    }

    // Don't check for repaint here; we need to wait until the layer has been
    // updated by subclasses before we know if we have to repaint (in setStyle()).

#if !PLATFORM(IOS_FAMILY)
    if (oldStyle && oldStyle->cursor() != style().cursor())
        protect(frame().eventHandler())->scheduleCursorUpdate();
#endif

    bool hadOutlineAuto = oldStyle && oldStyle->outlineStyle() == OutlineStyle::Auto;
    bool hasOutlineAuto = style().outlineStyle() == OutlineStyle::Auto;
    if (hasOutlineAuto != hadOutlineAuto) {
        updateOutlineAutoAncestor(hasOutlineAuto);
        issueRepaintForOutlineAuto(hasOutlineAuto ? usedStyle().outlineSize() : Style::effectiveOutlineSize(*oldStyle, oldStyle->usedZoomForLength(), document().deviceScaleFactor()));
    }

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

    if (settings().cssScrollAnchoringEnabled() && isLayoutDiff(diff) && newStyle->scrollAnchoringSuppressionStyleDidChange(oldStyle)) {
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
        if (style().outOfFlowPositionStyleDidChange(oldStyle)) {
            if (CheckedPtr controller = findNearestScrollAnchoringController(*this))
                controller->notifyChildHadSuppressingStyleChange(*this);
        }

        LOG_WITH_STREAM(ScrollAnchoring, stream << "RenderElement::styleDidChange: scroll anchoring suppression style change on " << *this);
        setScrollAnchoringSuppressionStyleChanged(true);
    }
}

void RenderElement::dirtyEnclosingLayerSVGChildrenIfNeeded()
{
    ASSERT(isSVGLayerAwareRenderer());
    if (!hasLayer() && document().settings().layerBasedSVGEngineEnabled()) {
        if (CheckedPtr layer = enclosingLayer(); layer && layer->isSVGLayer())
            layer->dirtyChildrenInDOMOrderForSVG();
    }
}

void RenderElement::insertedIntoTree()
{
    if (m_mayHaveLayerInSubtree)
        setMayHaveLayerInSubtreeIncludingAncestors();

    if (m_mayHaveNonScalingStrokeInSubtree)
        setMayHaveNonScalingStrokeInSubtreeIncludingAncestors();

    // Keep our layer hierarchy updated. Optimize for the common case where we don't have any children
    // and don't have a layer attached to ourselves.
    if (firstChild() || hasLayer()) {
        if (CheckedPtr parentLayer = layerParent())
            addLayers(*this, *this, *parentLayer);
    }

    // If |this| is visible but this object was not, tell the layer it has some visible content
    // that needs to be drawn and layer visibility optimization can't be used
    if (parent()->usedStyle().visibility() != UsedVisibility::Visible && usedStyle().visibility() == UsedVisibility::Visible && !hasSelfPaintingLayer()) {
        if (auto* parentLayer = layerParent())
            parentLayer->dirtyVisibleContentStatus();
    }

    // Dirty the enclosing layer's SVG children list when a non-layer SVG renderer is inserted.
    // Layer children are handled by RenderLayer::addChild -> dirtyPaintOrderListsOnChildChange.
    if (isSVGLayerAwareRenderer())
        dirtyEnclosingLayerSVGChildrenIfNeeded();

    RenderObject::insertedIntoTree();
}

void RenderElement::willBeRemovedFromTree()
{
    if (isLegend()) {
        if (CheckedPtr fieldset = dynamicDowncast<RenderBlock>(parent()); fieldset && fieldset->isFieldset())
            fieldset->setIntrinsicBorderForFieldset({ });
    }

    // If we remove a visible child from an invisible parent, we don't know the layer visibility any more.
    if (parent()->usedStyle().visibility() != UsedVisibility::Visible && usedStyle().visibility() == UsedVisibility::Visible && !hasSelfPaintingLayer()) {
        // FIXME: should get parent layer. Necessary?
        if (auto* enclosingLayer = parent()->enclosingLayer())
            enclosingLayer->dirtyVisibleContentStatus();
    }

    // Dirty the enclosing layer's SVG children list when a non-layer SVG renderer is removed.
    // Layer children are handled by RenderLayer::removeChild -> dirtyPaintOrderListsOnChildChange.
    if (isSVGLayerAwareRenderer())
        dirtyEnclosingLayerSVGChildrenIfNeeded();

    // Keep our layer hierarchy updated.
    if (firstChild() || hasLayer())
        removeLayers();

    RenderObject::willBeRemovedFromTree();
}

inline void RenderElement::clearSubtreeLayoutRootIfNeeded() const
{
    if (renderTreeBeingDestroyed())
        return;

    if (view().frameView().layoutContext().subtreeLayoutRoot() != this)
        return;

    // Normally when a renderer is detached from the tree, the appropriate dirty bits get set
    // which ensures that this renderer is no longer the layout root.
    ASSERT_NOT_REACHED();
    
    // This indicates a failure to layout the child, which is why
    // the layout root is still set to |this|. Make sure to clear it
    // since we are getting destroyed.
    view().frameView().layoutContext().clearSubtreeLayoutRoot();
}

void RenderElement::willBeDestroyed()
{
#if ENABLE(CONTENT_CHANGE_OBSERVER)
    if (!renderTreeBeingDestroyed() && element())
        protect(protect(document())->contentChangeObserver())->rendererWillBeDestroyed(protect(*element()));
#endif
    if (Style::hasImageWithAttachment(style().backgroundLayers(), FillAttachment::FixedBackground) && !settings().fixedBackgroundsPaintRelativeToDocument())
        protect(view().frameView())->removeSlowRepaintObject(*this);

    unregisterForVisibleInViewportCallback();

    if (hasCounterNodeMap())
        RenderCounter::destroyCounterNodes(*this);

    RenderObject::willBeDestroyed();

    clearSubtreeLayoutRootIfNeeded();

    auto unregisterImages = [&](const Style::ComputedStyle& style) {
        forEachRegisteredImageInStyle(style, [&](Style::Image& image) {
            image.removeClient(protect(styleImageClient()));
        });
    };

    if (hasInitializedStyle()) {
        CheckedRef style = this->style();
        unregisterImages(style);

        if (style->hasOutline())
            view().decrementRendersWithOutline();

        if (style->filter().hasFilterThatMovesPixels())
            view().decrementRenderersWithPixelMovingFilter();

        if (style->pageName().isCustomIdent())
            view().frameView().layoutContext().decrementRenderersWithNamedPage();

        if (CheckedPtr firstLineStyle = style->pseudoElementStyle({ PseudoElementType::FirstLine }))
            unregisterImages(*firstLineStyle);
    }

    if (m_hasPausedImageAnimations)
        protect(view())->removeRendererWithPausedImageAnimations(*this);

    if (style().contentVisibility() == ContentVisibility::Auto && element())
        ContentVisibilityDocumentState::rendererWillBeDestroyed(*protect(element()));
}

void RenderElement::setNeedsOutOfFlowMovementLayout(const Style::ComputedStyle* oldStyle)
{
    ASSERT(!isSetNeedsLayoutForbidden());
    if (needsOutOfFlowMovementLayout())
        return;
    InspectorInstrumentation::willInvalidateLayout(*this);
    setNeedsOutOfFlowMovementLayoutBit(true);
    scheduleLayout(markContainingBlocksForLayout());
    if (hasLayer()) {
        if (oldStyle && Style::differenceRequiresLayerRepaint(style(), *oldStyle, downcast<RenderLayerModelObject>(*this).layer()->isComposited()))
            setLayerNeedsFullRepaint();
        else
            setLayerNeedsFullRepaintForOutOfFlowMovementLayout();
    }
}

void RenderElement::clearChildNeedsLayout()
{
    setNormalChildNeedsLayoutBit(false);
    setOutOfFlowChildNeedsLayoutBit(false);
    setNeedsSimplifiedNormalFlowLayoutBit(false);
    setNeedsOutOfFlowMovementLayoutBit(false);
    setOutOfFlowChildNeedsStaticPositionLayoutBit(false);
}

void RenderElement::setNeedsLayoutForStyleDifference(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    if (diff == Style::DifferenceResult::Layout)
        setNeedsLayoutAndInvalidateContentLogicalWidths();
    else if (diff == Style::DifferenceResult::LayoutOutOfFlowMovementOnly)
        setNeedsOutOfFlowMovementLayout(oldStyle);
    else if (diff == Style::DifferenceResult::OverflowAndOutOfFlowMovement) {
        setNeedsOutOfFlowMovementLayout(oldStyle);
        setNeedsLayoutForOverflowChange();
    } else if (diff == Style::DifferenceResult::Overflow)
        setNeedsLayoutForOverflowChange();
    else if (diff < Style::DifferenceResult::LayoutOutOfFlowMovementOnly && diff.contextSensitiveProperties.contains(Style::DifferenceContextSensitiveProperty::Transform))
        setContainingBlockNeedsLayoutForOverflowChange();
}

// Recomputes the scrollable overflow this box contributes to, without laying out or repainting the box itself.
void RenderElement::setContainingBlockNeedsLayoutForOverflowChange()
{
    if (!is<RenderBox>(*this) || isRenderSVGBlock())
        return;
    // The main thread does not follow an accelerated animation frame by frame, so the overflow would snapshot
    // an arbitrary point of it. The style change that ends the animation updates the overflow.
    if (auto styleable = Styleable::fromRenderer(*this); styleable && styleable->isRunningOrAboutToRunAcceleratedTransformRelatedAnimation())
        return;
    CheckedPtr<RenderElement> containingBlock = this->containingBlock();
    if (!containingBlock || containingBlock->isRenderSVGBlock())
        return;
    ASSERT(!containingBlock->isSetNeedsLayoutForbidden());
    if (containingBlock->overflowChangesMayAffectLayout()) {
        containingBlock->setNeedsLayout();
        return;
    }
    if (containingBlock->needsSimplifiedNormalFlowLayout())
        return;
    InspectorInstrumentation::willInvalidateLayout(*containingBlock);
    containingBlock->setNeedsSimplifiedNormalFlowLayoutBit(true);
    scheduleLayout(protect(containingBlock->markContainingBlocksForLayout()));
}

void RenderElement::setNeedsLayoutForOverflowChange()
{
    ASSERT(!isSetNeedsLayoutForbidden());
    // FIXME: Eagerly preventing simplified layout due to the (unlikely) possibility of a size change
    // is possibly wasteful. We could in theory detect an actual change during layout, and
    // unwind back to restart proper layout.
    if (overflowChangesMayAffectLayout()) {
        setNeedsLayout();
        return;
    }
    if (needsSimplifiedNormalFlowLayout())
        return;
    InspectorInstrumentation::willInvalidateLayout(*this);
    setNeedsSimplifiedNormalFlowLayoutBit(true);
    scheduleLayout(protect(markContainingBlocksForLayout()));
    if (hasLayer())
        setLayerNeedsFullRepaint();
}

void RenderElement::setOutOfFlowChildNeedsStaticPositionLayout()
{
    // FIXME: Currently this dirty bit has a very limited useage but should be expanded to
    // optimize all kinds of out-of-flow cases.
    // It's also assumed that regular, positioned child related bits are already set.
    ASSERT(!isSetNeedsLayoutForbidden());
    ASSERT(outOfFlowChildNeedsLayout() || selfNeedsLayout() || needsSimplifiedNormalFlowLayout() || !parent());
    InspectorInstrumentation::willInvalidateLayout(*this);
    setOutOfFlowChildNeedsStaticPositionLayoutBit(true);
}

static inline void paintPhase(RenderElement& element, PaintPhase phase, PaintInfo& paintInfo, const LayoutPoint& childPoint)
{
    paintInfo.phase = phase;
    Paint::paint(element, paintInfo, childPoint);
}

void RenderElement::paintAsInlineBlock(PaintInfo& paintInfo, const LayoutPoint& childPoint)
{
    // Paint all phases atomically, as though the element established its own stacking context.
    // (See Appendix E.2, section 6.4 on inline block/table/replaced elements in the CSS2.1 specification.)
    // This is also used by other elements (e.g. flex items and grid items).
    PaintPhase paintPhaseToUse = isExcludedAndPlacedInBorder() ? paintInfo.phase : PaintPhase::Foreground;
    bool paintsAllPhasesAtomically = paintInfo.phase == PaintPhase::Selection
        || paintInfo.phase == PaintPhase::TextClip
        || paintInfo.phase == PaintPhase::EventRegion
        || paintInfo.phase == PaintPhase::Accessibility
#if ENABLE(ADAPTIVE_DARK_MODE)
        || paintInfo.phase == PaintPhase::AXCustomColorComputeBackdrops
        || paintInfo.phase == PaintPhase::AXCustomColorCollectBackgrounds
#endif
        ;
    if (paintsAllPhasesAtomically)
        Paint::paint(*this, paintInfo, childPoint);
    else if (paintInfo.phase == paintPhaseToUse) {
        paintPhase(*this, PaintPhase::BlockBackground, paintInfo, childPoint);
        paintPhase(*this, PaintPhase::ChildBlockBackgrounds, paintInfo, childPoint);
        paintPhase(*this, PaintPhase::Float, paintInfo, childPoint);
        paintPhase(*this, PaintPhase::Foreground, paintInfo, childPoint);
        paintPhase(*this, PaintPhase::Outline, paintInfo, childPoint);

        // Reset |paintInfo| to the original phase.
        paintInfo.phase = paintPhaseToUse;
    }
}

void RenderElement::layout()
{
    StackStats::LayoutCheckPoint layoutCheckPoint;
    ASSERT(needsLayout());
    for (CheckedPtr child = firstChild(); child; child = child->nextSibling()) {
        if (child->needsLayout())
            downcast<RenderElement>(*child).layout();
        ASSERT(!child->needsLayout());
    }
    clearNeedsLayout();
}

IntBoxExtent RenderElement::computeFilterOutsets() const
{
    if (!hasFilter())
        return { };

    auto zoom = style().usedZoomForLength();

    if (auto outsets = style().filter().calculateOutsets(zoom))
        return *outsets;

    // FIXME: Need to compute outsets for reference filters: webkit.org/b/237538.
    return { };
}

template<typename FillLayers> static bool mustRepaintFillLayers(const RenderElement& renderer, const FillLayers& layers)
{
    // Nobody will use multiple layers without wanting fancy positioning.
    if (layers.usedLength() > 1)
        return true;

    auto& layer = layers.usedFirst();

    // Make sure we have a valid image.
    RefPtr image = layer.image().tryStyleImage();
    if (!image || !image->canRender(&renderer))
        return false;

    if (!layer.positionX().isKnownZero() || !layer.positionY().isKnownZero())
        return true;

    return WTF::switchOn(layer.size(),
        [](const CSS::Keyword::Contain&) {
            return true;
        },
        [](const CSS::Keyword::Cover&) {
            return true;
        },
        [&](const Style::BackgroundSize::LengthSize& size) {
            if (size.width().isPercentOrCalculated() || size.height().isPercentOrCalculated())
                return true;
            // If the image has neither an intrinsic width nor an intrinsic height, its size is determined as for 'contain'.
            if ((size.width().isAuto() || size.height().isAuto()) && image->isGeneratedImage())
                return true;
            return false;
        }
    );
}

bool RenderElement::repaintAfterLayoutIfNeeded(SingleThreadWeakPtr<const RenderLayerModelObject>&& repaintContainer, RequiresFullRepaint requiresFullRepaint, const RepaintRects& oldRects, const RepaintRects& newRects)
{
    if (view().printing())
        return false; // Don't repaint if we're printing.

    auto oldClippedOverflowRect = oldRects.clippedOverflowRect;
    auto newClippedOverflowRect = newRects.clippedOverflowRect;
    bool haveOutlinesBoundsRects = oldRects.outlineBoundsRect && newRects.outlineBoundsRect;

    if (oldClippedOverflowRect.isEmpty() && newClippedOverflowRect.isEmpty())
        return true;

    auto mustFullRepaintOnSizeChange = [&](LayoutRect oldOutlineBounds, LayoutRect newOutlineBounds) {
        if (hasMask() && mustRepaintFillLayers(*this, style().maskLayers()))
            return true;

        if (hasFilter() && !computeFilterOutsets().isZero())
            return true;

        if (usedStyle().hasBorderRadius()) {
            // If the border radius changed, repaints at style change time will take care of that.
            // This code is attempting to detect whether border-radius constraining based on box size
            // affects the radii, using the outlineBoundsRect as a proxy for the border box.
            auto oldShapeApproximation = Paint::BorderShapePainter::shapeForBorderRect(usedStyle(), oldOutlineBounds);
            auto newShapeApproximation = Paint::BorderShapePainter::shapeForBorderRect(usedStyle(), newOutlineBounds);
            if (oldShapeApproximation.radii() != newShapeApproximation.radii())
                return true;
        }

        // If we don't have a background/border/mask, then nothing to do.
        if (!hasVisibleBoxDecorations())
            return false;

        if (mustRepaintFillLayers(*this, style().backgroundLayers()))
            return true;

        // Our fill layers are ok. Let's check border.
        if (style().border().hasBorder() && borderImageIsLoadedAndCanBeRendered())
            return true;

        return false;
    };

    auto fullRepaint = [&]() {
        if (requiresFullRepaint == RequiresFullRepaint::Yes)
            return true;

        if (oldClippedOverflowRect.isEmpty() || newClippedOverflowRect.isEmpty())
            return true;

        if (!oldClippedOverflowRect.intersects(newClippedOverflowRect))
            return true;

        if (!haveOutlinesBoundsRects)
            return false;

        // If our outline bounds rect moved, we have to repaint everything.
        if (oldRects.outlineBoundsRect->location() != newRects.outlineBoundsRect->location())
            return true;

        // If our outline bounds rect resized (as a proxy for a border box resize),
        // we have to repaint if we paint content that scales with the size.
        if (oldRects.outlineBoundsRect->size() != newRects.outlineBoundsRect->size() && mustFullRepaintOnSizeChange(*oldRects.outlineBoundsRect, *newRects.outlineBoundsRect))
            return true;

        return false;
    }();

    if (!repaintContainer)
        repaintContainer = &view();

    if (fullRepaint) {
        if (newClippedOverflowRect.contains(oldClippedOverflowRect))
            repaintUsingContainer(WeakPtr { repaintContainer }, newClippedOverflowRect);
        else if (oldClippedOverflowRect.contains(newClippedOverflowRect))
            repaintUsingContainer(WeakPtr { repaintContainer }, oldClippedOverflowRect);
        else {
            repaintUsingContainer(WeakPtr { repaintContainer }, oldClippedOverflowRect);
            repaintUsingContainer(WeakPtr { repaintContainer }, newClippedOverflowRect);
        }
        return true;
    }

    if (oldRects == newRects)
        return false;

    LayoutUnit deltaLeft = newClippedOverflowRect.x() - oldClippedOverflowRect.x();
    if (deltaLeft > 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(oldClippedOverflowRect.x(), oldClippedOverflowRect.y(), deltaLeft, oldClippedOverflowRect.height()));
    else if (deltaLeft < 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(newClippedOverflowRect.x(), newClippedOverflowRect.y(), -deltaLeft, newClippedOverflowRect.height()));

    LayoutUnit deltaRight = newClippedOverflowRect.maxX() - oldClippedOverflowRect.maxX();
    if (deltaRight > 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(oldClippedOverflowRect.maxX(), newClippedOverflowRect.y(), deltaRight, newClippedOverflowRect.height()));
    else if (deltaRight < 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(newClippedOverflowRect.maxX(), oldClippedOverflowRect.y(), -deltaRight, oldClippedOverflowRect.height()));

    LayoutUnit deltaTop = newClippedOverflowRect.y() - oldClippedOverflowRect.y();
    if (deltaTop > 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(oldClippedOverflowRect.x(), oldClippedOverflowRect.y(), oldClippedOverflowRect.width(), deltaTop));
    else if (deltaTop < 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(newClippedOverflowRect.x(), newClippedOverflowRect.y(), newClippedOverflowRect.width(), -deltaTop));

    LayoutUnit deltaBottom = newClippedOverflowRect.maxY() - oldClippedOverflowRect.maxY();
    if (deltaBottom > 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(newClippedOverflowRect.x(), oldClippedOverflowRect.maxY(), newClippedOverflowRect.width(), deltaBottom));
    else if (deltaBottom < 0)
        repaintUsingContainer(WeakPtr { repaintContainer }, LayoutRect(oldClippedOverflowRect.x(), newClippedOverflowRect.maxY(), oldClippedOverflowRect.width(), -deltaBottom));

    if (!haveOutlinesBoundsRects || *oldRects.outlineBoundsRect == *newRects.outlineBoundsRect)
        return false;

    auto oldOutlineBoundsRect = *oldRects.outlineBoundsRect;
    auto newOutlineBoundsRect = *newRects.outlineBoundsRect;

    // Repainting the delta of the old and new clipped overflow rects is not sufficient when the box has outlines border and shadows,
    // because a size change has to repaint those areas affected by such decorations.
    // It's not really correct to do math here with oldOutlineBoundsRect/newOutlineBoundsRect and local shadow/radius values, since
    // oldOutlineBoundsRect/newOutlineBoundsRect are in the coordinate space of the repaint container, and have been mapped through ancestor transforms.

    auto outlineWidth = LayoutUnit { usedStyle().outlineSize() };

    CheckedRef style = this->style();
    auto zoom = style->usedZoomForLength();

    auto insetShadowExtent = Style::shadowInsetExtent(style->boxShadow(), zoom);
    auto sizeDelta = LayoutSize { absoluteValue(newOutlineBoundsRect.width() - oldOutlineBoundsRect.width()), absoluteValue(newOutlineBoundsRect.height() - oldOutlineBoundsRect.height()) };
    if (sizeDelta.width()) {
        auto [shadowLeft, shadowRight] = Style::shadowHorizontalExtent(style->boxShadow(), zoom);

        auto insetExtent = [&] {
            // Inset "content" is inside the border box (e.g. border, negative outline and box shadow).
            auto borderRightExtent = [&] -> LayoutUnit {
                auto* renderBox = dynamicDowncast<RenderBox>(*this);
                if (!renderBox)
                    return { };
                auto borderBoxSize = renderBox->borderBoxSize();
                return std::max({
                    renderBox->borderRight(),
                    renderBox->usedStyle().borderTopRightRadius(borderBoxSize).width(),
                    renderBox->usedStyle().borderBottomRightRadius(borderBoxSize).width(),
                });
            };
            auto outlineRightInsetExtent = [&] -> LayoutUnit {
                auto offset = usedStyle().outlineOffset();
                return offset < 0 ? -offset : 0_lu;
            };
            auto boxShadowRightInsetExtent = [&] {
                // Turn negative box shadow offset into inset.
                auto inset = std::min(insetShadowExtent.right(), shadowLeft);
                // Clip inset shadow at the clipped overflow rect. We would never paint outside.
                return inset < 0 ? std::min(-inset, std::min(newClippedOverflowRect.width(), oldClippedOverflowRect.width())) : 0_lu;
            };
            // Outline starts at the border box while box shadow starts at the padding box.
            return std::max(outlineRightInsetExtent(), borderRightExtent() + boxShadowRightInsetExtent());
        };
        auto outsetExtent = [&] {
            // Outset "content" is outside of the border box (e.g. regular outline and box shadow).
            return std::max(outlineWidth, shadowRight);
        };
        auto decorationRightExtent = insetExtent() + outsetExtent();
        // Both inset and outset "decorations" are within the "outline and box shadow" box.
        auto decorationLeft = newOutlineBoundsRect.x() + std::min(newOutlineBoundsRect.width(), oldOutlineBoundsRect.width()) - decorationRightExtent;
        auto clippedBoundsRight = std::min(newClippedOverflowRect.maxX(), oldClippedOverflowRect.maxX());
        auto damageExtentWithinClippedOverflow = clippedBoundsRight - decorationLeft;
        if (damageExtentWithinClippedOverflow > 0) {
            damageExtentWithinClippedOverflow = std::min(sizeDelta.width() + decorationRightExtent, damageExtentWithinClippedOverflow);
            auto damagedRect = LayoutRect { decorationLeft, newOutlineBoundsRect.y(), damageExtentWithinClippedOverflow, std::max(newOutlineBoundsRect.height(), oldOutlineBoundsRect.height()) };
            repaintUsingContainer(WeakPtr { repaintContainer }, damagedRect);
        }
    }
    if (sizeDelta.height()) {
        auto [shadowTop, shadowBottom] = Style::shadowVerticalExtent(style->boxShadow(), zoom);

        auto insetExtent = [&] {
            // Inset "content" is inside the border box (e.g. border, negative outline and box shadow).
            auto borderBottomExtent = [&]() -> LayoutUnit {
                auto* renderBox = dynamicDowncast<RenderBox>(*this);
                if (!renderBox)
                    return { };
                auto borderBoxSize = renderBox->borderBoxSize();
                return std::max({
                    renderBox->borderBottom(),
                    renderBox->usedStyle().borderBottomLeftRadius(borderBoxSize).height(),
                    renderBox->usedStyle().borderBottomRightRadius(borderBoxSize).height(),
                });
            };
            auto outlineBottomInsetExtent = [&] -> LayoutUnit {
                auto offset = usedStyle().outlineOffset();
                return offset < 0 ? -offset : 0_lu;
            };
            auto boxShadowBottomInsetExtent = [&]() -> LayoutUnit {
                // Turn negative box shadow offset into inset.
                auto inset = std::min(insetShadowExtent.bottom(), shadowTop);
                // Clip inset shadow at the clipped overflow rect. We would never paint outside.
                return inset < 0 ? std::min(-inset, std::min(newClippedOverflowRect.height(), oldClippedOverflowRect.height())) : 0_lu;
            };
            // Outline starts at the border box while box shadow starts at the padding box.
            return std::max(outlineBottomInsetExtent(), borderBottomExtent() + boxShadowBottomInsetExtent());
        };
        auto outsetExtent = [&] {
            // Outset "content" is outside of the border box (e.g. regular outline and box shadow).
            return std::max(outlineWidth, shadowBottom);
        };
        auto decorationBottomExtent = insetExtent() + outsetExtent();
        // Both inset and outset "decorations" are within the "outline and box shadow" box.
        auto decorationTop = std::min(newOutlineBoundsRect.maxY(), oldOutlineBoundsRect.maxY()) - decorationBottomExtent;
        auto clippedBoundsBottom = std::min(newClippedOverflowRect.maxY(), oldClippedOverflowRect.maxY());
        auto damageExtentWithinClippedOverflow = clippedBoundsBottom - decorationTop;
        if (damageExtentWithinClippedOverflow > 0) {
            damageExtentWithinClippedOverflow = std::min(sizeDelta.height() + decorationBottomExtent, damageExtentWithinClippedOverflow);
            auto damagedRect = LayoutRect { newOutlineBoundsRect.x(), decorationTop, std::max(newOutlineBoundsRect.width(), oldOutlineBoundsRect.width()), damageExtentWithinClippedOverflow };
            repaintUsingContainer(WeakPtr { repaintContainer }, damagedRect);
        }
    }
    return false;
}

bool RenderElement::borderImageIsLoadedAndCanBeRendered() const
{
    ASSERT(style().border().hasBorder());

    RefPtr borderImage = style().borderImageSource().tryStyleImage();
    return borderImage && borderImage->canRender(this) && borderImage->isLoaded(this);
}

bool RenderElement::mayCauseRepaintInsideViewport(const IntRect* optionalViewportRect) const
{
    Ref frameView = view().frameView();
    if (frameView->isOffscreen())
        return false;

    if (!hasNonVisibleOverflow()) {
        // FIXME: Computing the overflow rect is expensive if any descendant has
        // its own self-painting layer. As a result, we prefer to abort early in
        // this case and assume it may cause us to repaint inside the viewport.
        if (!hasLayer() || downcast<RenderLayerModelObject>(*this).layer()->firstChild())
            return true;
    }

    // Compute viewport rect if it was not provided.
    const IntRect& visibleRect = optionalViewportRect ? *optionalViewportRect : frameView->windowToContents(frameView->windowClipRect());
    return visibleRect.intersects(enclosingIntRect(absoluteClippedOverflowRectForRepaint()));
}

bool RenderElement::isVisibleIgnoringGeometry() const
{
    if (document().activeDOMObjectsAreSuspended())
        return false;
    if (usedStyle().visibility() != UsedVisibility::Visible)
        return false;
    if (protect(view().frameView())->isOffscreen())
        return false;

    return true;
}

bool RenderElement::isVisibleInDocumentRect(const IntRect& documentRect) const
{
    if (!isVisibleIgnoringGeometry())
        return false;

    // Use background rect if we are the root or if we are the body and the background is propagated to the root.
    // FIXME: This is overly conservative as the image may not be a background-image, in which case it will not
    // be propagated to the root. At this point, we unfortunately don't have access to the image anymore so we
    // can no longer check if it is a background image.
    auto backgroundIsPaintedByRoot = isDocumentElementRenderer() || (isBody() && !rendererHasBackground(protect(document().documentElement()->renderer())));
    LayoutRect backgroundPaintingRect = backgroundIsPaintedByRoot ? protect(view())->backgroundRect() : absoluteClippedOverflowRectForRepaint();
    if (!documentRect.intersects(enclosingIntRect(backgroundPaintingRect)))
        return false;

    return true;
}

bool RenderElement::isInsideEntirelyHiddenLayer() const
{
    if (isSVGLayerAwareRenderer() && document().settings().layerBasedSVGEngineEnabled() && enclosingLayer()->enclosingHiddenOrResourceContainerForSVG())
        return true;
    return usedStyle().visibility() != UsedVisibility::Visible && !enclosingLayer()->hasVisibleContent();
}

void RenderElement::registerForVisibleInViewportCallback()
{
    if (m_isRegisteredForVisibleInViewportCallback)
        return;
    m_isRegisteredForVisibleInViewportCallback = true;

    protect(view())->registerForVisibleInViewportCallback(*this);
}

void RenderElement::unregisterForVisibleInViewportCallback()
{
    if (!m_isRegisteredForVisibleInViewportCallback)
        return;
    m_isRegisteredForVisibleInViewportCallback = false;

    protect(view())->unregisterForVisibleInViewportCallback(*this);
}

void RenderElement::setVisibleInViewportState(VisibleInViewportState state)
{
    if (state == visibleInViewportState())
        return;
    m_visibleInViewportState = static_cast<unsigned>(state);
    visibleInViewportStateChanged();
}

void RenderElement::visibleInViewportStateChanged()
{
    ASSERT_NOT_REACHED();
}

bool RenderElement::isVisibleInViewport() const
{
    Ref frameView = view().frameView();
    auto visibleRect = frameView->windowToContents(frameView->windowClipRect());
    return isVisibleInDocumentRect(visibleRect);
}

void RenderElement::imageFrameAvailable(const Style::Image& image)
{
    if (RefPtr element = this->element()) {
        if (RefPtr cachedImage = image.cachedImage(); cachedImage && protect(cachedImage->image())->isBitmapImage())
            element->dispatchWebKitImageReadyEventForTesting();
    }
}

void RenderElement::imageAnimationPaused(const Style::Image&)
{
    protect(view())->addRendererWithPausedImageAnimations(*this);
}

bool RenderElement::isShowingImageVisiblyInDocument(const Document& document) const
{
    return &this->document() == &document && isVisibleInViewport();
}

void RenderElement::imageFinishedLoading(const Style::Image& image)
{
    imageContentChanged(image);
}

bool RenderElement::allowsAnimation() const
{
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
        return imageElement->allowsAnimation();
    return page().imageAnimationEnabled();
}

Ref<ImageAnimationTimeline> RenderElement::imageAnimationTimeline() const
{
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
        return imageElement->imageAnimationTimeline();
    return page().imageAnimationTimeline();
}

void RenderElement::imageContentChanged(const Style::Image& image)
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    bool hasHDRContent = image.hasHDRContent();

    if (!document().hasHDRContent()) {
        if (hasHDRContent)
            protect(document())->setHasHDRContent();
    }

    if (document().hasHDRContent()) {
        if (hasHDRContent) {
            RefPtr element = this->element();
            if (element)
                element->invalidateStyleAndLayerComposition();
        }

        if (CheckedPtr layer = enclosingLayer()) {
            auto changeType = hasHDRContent ? ContentChangeType::HDRImage : ContentChangeType::Image;
            layer->contentChanged(changeType);
        }
    }
#else
    UNUSED_PARAM(image);
#endif
}

void RenderElement::scheduleRenderingUpdateForImage(const Style::Image& image)
{
    if (RefPtr cachedImage = image.cachedImage())
        protect(protect(document())->cachedResourceLoader())->scheduleRenderingUpdateForImage(*cachedImage);
}

bool RenderElement::repaintForPausedImageAnimationsIfNeeded(const IntRect& visibleRect)
{
    ASSERT(m_hasPausedImageAnimations);

    bool hasAnimation = false;
    forEachStyleImage([&](Style::Image& image) {
        hasAnimation = hasAnimation || image.hasAnimation();
    });
    if (!hasAnimation)
        return true;

    if (!allowsAnimation() || !isVisibleInDocumentRect(visibleRect))
        return false;

    repaint();

    forEachStyleImage([](Style::Image& image) {
        image.startAnimation();
    });

    // For directly-composited animated GIFs it does not suffice to call repaint() to resume animation. We need to mark the image as changed.
    if (CheckedPtr modelObject = dynamicDowncast<RenderBoxModelObject>(*this))
        modelObject->contentChanged(ContentChangeType::Image);

    return true;
}

const Style::ComputedStyle* RenderElement::lazyPseudoElementStyle(const Style::PseudoElementIdentifier& pseudoElementIdentifier, const Style::ComputedStyle* parentStyle) const
{
    ASSERT(Style::isHighlightPseudoElement(pseudoElementIdentifier.type) || pseudoElementIdentifier.type == PseudoElementType::InternalWritingSuggestions);

    // hasPseudoStyle is only tracked for public pseudo types.
    if (allPublicPseudoElementTypes.contains(pseudoElementIdentifier.type) && !style().hasPseudoStyle(pseudoElementIdentifier.type))
        return nullptr;

    auto* cachedStyle = style().pseudoElementStyle(pseudoElementIdentifier);
    if (cachedStyle)
        return cachedStyle;

    std::unique_ptr<Style::ComputedStyle> result = resolvePseudoElementStyle(pseudoElementIdentifier, parentStyle);
    if (result) {
        return protect(const_cast<Style::ComputedStyle&>(style()))->addPseudoElementStyle(WTF::move(result));
    }
    return nullptr;
}

std::unique_ptr<Style::ComputedStyle> RenderElement::resolvePseudoElementStyle(const Style::PseudoElementRequest& pseudoElementRequest, const Style::ComputedStyle* parentStyle, const Style::ComputedStyle* ownStyle) const
{
    if (allPublicPseudoElementTypes.contains(pseudoElementRequest.type()) && !ownStyle && !style().hasPseudoStyle(pseudoElementRequest.type()))
        return nullptr;

    if (!parentStyle) {
        ASSERT(!ownStyle);
        parentStyle = &style();
    }

    if (isAnonymous())
        return nullptr;

    Ref element = *this->element();
    Ref styleResolver = element->styleResolver();

    auto resolvedStyle = styleResolver->styleForPseudoElement(element, pseudoElementRequest, { parentStyle });
    if (!resolvedStyle)
        return nullptr;

    Style::loadPendingResources(protect(*resolvedStyle->style), protect(document()), element.ptr());

    return WTF::move(resolvedStyle->style);
}

RenderElement* RenderElement::rendererForPseudoStyleAcrossShadowBoundary() const
{
    if (auto* root = element()->containingShadowRoot()) {
        if (root->mode() == ShadowRootMode::UserAgent) {
            auto* currentElement = element()->shadowHost();
            // When an element has display: contents, this element doesn't have a renderer
            // and its children will render as children of the parent element.
            while (currentElement && currentElement->hasDisplayContents())
                currentElement = currentElement->parentElement();
            if (currentElement)
                return currentElement->renderer();
        }
    }

    return nullptr;
}

const Style::ComputedStyle* RenderElement::textSegmentPseudoStyle(PseudoElementType pseudoElementType) const
{
    if (isAnonymous())
        return nullptr;

    if (auto* pseudoStyle = lazyPseudoElementStyle({ pseudoElementType })) {
        // We intentionally return the pseudo style here if it exists before ascending to the
        // shadow host element. This allows us to apply pseudo styles in user agent shadow
        // roots, instead of always deferring to the shadow host's selection pseudo style.
        return pseudoStyle;
    }

    if (auto* renderer = rendererForPseudoStyleAcrossShadowBoundary())
        return renderer->lazyPseudoElementStyle({ pseudoElementType });

    return nullptr;
}

template<typename Property>
Color RenderElement::selectionColor() const
{
    // If the element is unselectable, or we are only painting the selection,
    // don't override the foreground color with the selection foreground color.
    if (style().usedUserSelect() == UserSelect::None
        || (view().frameView().paintBehavior().containsAny({ PaintBehavior::SelectionOnly, PaintBehavior::SelectionAndBackgroundsOnly })))
        return Color();

    if (CheckedPtr pseudoStyle = selectionPseudoStyle(); pseudoStyle && pseudoStyle->hasAuthorHighlightColors()) {
        Style::ColorPropertyResolver<Style::ColorPropertyTraits<Property>> colorPropertyResolver { *pseudoStyle };
        auto color = colorPropertyResolver.visitedDependentColorApplyingColorFilter();
        if (!color.isValid())
            color = pseudoStyle->visitedDependentColorApplyingColorFilter();
        return color;
    }

    auto styleColorOptions = this->styleColorOptions(StyleColorOptionsPurpose::Rendering);

    if (frame().selection().isFocusedAndActive())
        return theme().activeSelectionForegroundColor(styleColorOptions);
    return theme().inactiveSelectionForegroundColor(styleColorOptions);
}

const Style::ComputedStyle* RenderElement::selectionPseudoStyle() const
{
    return textSegmentPseudoStyle(PseudoElementType::Selection);
}

Color RenderElement::selectionForegroundColor() const
{
    return selectionColor<PropertyNameConstant<CSSPropertyID::WebkitTextFillColor>>();
}

Color RenderElement::selectionEmphasisMarkColor() const
{
    return selectionColor<PropertyNameConstant<CSSPropertyID::TextEmphasisColor>>();
}

Color RenderElement::selectionBackgroundColor() const
{
    if (style().usedUserSelect() == UserSelect::None)
        return Color();

    auto styleColorOptions = this->styleColorOptions(StyleColorOptionsPurpose::Rendering);

    if (frame().selection().shouldShowBlockCursor() && frame().selection().isCaret())
        return theme().transformSelectionBackgroundColor(protect(style())->visitedDependentColorApplyingColorFilter(), styleColorOptions);

    auto pseudoStyleCandidate = this;
    if (pseudoStyleCandidate->isAnonymous())
        pseudoStyleCandidate = pseudoStyleCandidate->firstNonAnonymousAncestor();

    if (pseudoStyleCandidate) {
        CheckedPtr pseudoStyle = pseudoStyleCandidate->selectionPseudoStyle();
        if (pseudoStyle && pseudoStyle->hasAuthorHighlightColors() && pseudoStyle->visitedDependentUsedBackgroundColorApplyingColorFilter().isValid())
            return theme().transformSelectionBackgroundColor(pseudoStyle->visitedDependentUsedBackgroundColorApplyingColorFilter(), styleColorOptions);
    }

    if (frame().selection().isFocusedAndActive())
        return theme().activeSelectionBackgroundColor(styleColorOptions);
    return theme().inactiveSelectionBackgroundColor(styleColorOptions);
}

const Style::ComputedStyle* RenderElement::spellingErrorPseudoStyle() const
{
    return textSegmentPseudoStyle(PseudoElementType::SpellingError);
}

const Style::ComputedStyle* RenderElement::grammarErrorPseudoStyle() const
{
    return textSegmentPseudoStyle(PseudoElementType::GrammarError);
}

const Style::ComputedStyle* RenderElement::targetTextPseudoStyle() const
{
    return textSegmentPseudoStyle(PseudoElementType::TargetText);
}

FloatRect RenderElement::strokeBoundingBoxInLocalCoordinates() const
{
    // Map from SVG user space to the LBSE local coordinate system, anchored at nominalSVGLayoutLocation().
    // FIXME: RenderSVGInline returns the bounding box of its <text>, not that of the <tspan> itself.
    auto boundingBox = strokeBoundingBox();
    if (!document().settings().layerBasedSVGEngineEnabled() || !isSVGLayerAwareDescendantRenderer())
        return boundingBox;

    if (CheckedPtr text = RenderSVGText::locateRenderSVGTextAncestor(*this))
        boundingBox.moveBy(-text->nominalSVGLayoutLocation());
    else
        boundingBox.moveBy(-downcast<RenderLayerModelObject>(*this).nominalSVGLayoutLocation());
    return boundingBox;
}

bool RenderElement::getLeadingCorner(FloatPoint& point, bool& insideFixed) const
{
    if (isSVGRenderer()) {
        point = localToAbsoluteQuad(strokeBoundingBoxInLocalCoordinates(), MapCoordinatesMode::UseTransforms).boundingBox().minXMinYCorner();
        return true;
    }

    if (!isInline() || isBlockLevelReplacedOrAtomicInline()) {
        point = localToAbsolute(FloatPoint(), MapCoordinatesMode::UseTransforms, &insideFixed);
        return true;
    }

    // find the next text/image child, to get a position
    const RenderObject* o = this;
    while (o) {
        CheckedPtr p = o;
        if (RenderObject* child = o->firstChildSlow())
            o = child;
        else if (o->nextSibling())
            o = o->nextSibling();
        else {
            RenderObject* next = 0;
            while (!next && o->parent()) {
                o = o->parent();
                next = o->nextSibling();
            }
            o = next;

            if (!o)
                break;
        }
        ASSERT(o);

        if (!o->isInline() || o->isBlockLevelReplacedOrAtomicInline()) {
            point = o->localToAbsolute(FloatPoint(), MapCoordinatesMode::UseTransforms, &insideFixed);
            return true;
        }

        if (p->node() && p->node() == element() && is<RenderText>(*o) && !InlineIterator::lineLeftmostTextBoxFor(downcast<RenderText>(*o))) {
            // do nothing - skip unrendered whitespace that is a child or next sibling of the anchor
        } else if (is<RenderText>(*o) || o->isBlockLevelReplacedOrAtomicInline()) {
            point = FloatPoint();
            if (CheckedPtr textRenderer = dynamicDowncast<RenderText>(*o)) {
                // Use the text's own bounding box rather than the line box top, so that an inline
                // element sharing a tall line (e.g. with a large image) scrolls to its actual
                // position. This mirrors getTrailingCorner()'s use of linesBoundingBox().
                if (InlineIterator::lineLeftmostTextBoxFor(*textRenderer))
                    point.moveBy(textRenderer->linesBoundingBox().location());
            } else if (auto* box = dynamicDowncast<RenderBox>(*o))
                point.moveBy(box->location());
            point = protect(o->container())->localToAbsolute(point, MapCoordinatesMode::UseTransforms, &insideFixed);
            return true;
        }
    }

    // If the target doesn't have any children or siblings that could be used to calculate the scroll position, we must be
    // at the end of the document. Scroll to the bottom. FIXME: who said anything about scrolling?
    if (!o && document().view()) {
        point = FloatPoint(0, protect(document().view())->contentsHeight());
        return true;
    }
    return false;
}

bool RenderElement::getTrailingCorner(FloatPoint& point, bool& insideFixed) const
{
    if (isSVGRenderer()) {
        point = localToAbsoluteQuad(strokeBoundingBoxInLocalCoordinates(), MapCoordinatesMode::UseTransforms).boundingBox().maxXMaxYCorner();
        return true;
    }

    if (!isInline() || isBlockLevelReplacedOrAtomicInline()) {
        point = localToAbsolute(LayoutPoint(downcast<RenderBox>(*this).borderBoxSize()), MapCoordinatesMode::UseTransforms, &insideFixed);
        return true;
    }

    // find the last text/image child, to get a position
    const RenderObject* o = this;
    while (o) {
        if (RenderObject* child = o->lastChildSlow())
            o = child;
        else if (o->previousSibling())
            o = o->previousSibling();
        else {
            RenderObject* prev = 0;
            while (!prev) {
                o = o->parent();
                if (!o)
                    return false;
                prev = o->previousSibling();
            }
            o = prev;
        }
        ASSERT(o);
        if (is<RenderText>(*o) || o->isBlockLevelReplacedOrAtomicInline()) {
            point = FloatPoint();
            if (CheckedPtr textRenderer = dynamicDowncast<RenderText>(*o)) {
                LayoutRect linesBox = textRenderer->linesBoundingBox();
                if (!linesBox.maxX() && !linesBox.maxY())
                    continue;
                point.moveBy(linesBox.maxXMaxYCorner());
                point = protect(o->container())->localToAbsolute(point, MapCoordinatesMode::UseTransforms, &insideFixed);
                return true;
            }
            // Like the leading corner, map from the box itself, whose location may not be in the coordinate space of its container (e.g. an
            // out-of-flow box positioned relative to an inline box).
            point = o->localToAbsolute(LayoutPoint(downcast<RenderBox>(*o).borderBoxSize()), MapCoordinatesMode::UseTransforms, &insideFixed);
            return true;
        }
    }
    return true;
}

LayoutRect RenderElement::absoluteAnchorRect(bool* insideFixed) const
{
    FloatPoint leading, trailing;
    bool leadingInFixed = false;
    bool trailingInFixed = false;
    getLeadingCorner(leading, leadingInFixed);
    getTrailingCorner(trailing, trailingInFixed);

    FloatPoint upperLeft = leading;
    FloatPoint lowerRight = trailing;

    // Vertical writing modes might mean the leading point is not in the top left
    if (!isInline() || isBlockLevelReplacedOrAtomicInline()) {
        upperLeft = FloatPoint(std::min(leading.x(), trailing.x()), std::min(leading.y(), trailing.y()));
        lowerRight = FloatPoint(std::max(leading.x(), trailing.x()), std::max(leading.y(), trailing.y()));
    } // Otherwise, it's not obvious what to do.

    if (insideFixed) {
        // For now, just look at the leading corner. Handling one inside fixed and one not would be tricky.
        *insideFixed = leadingInFixed;
    }

    return enclosingLayoutRect(FloatRect(upperLeft, lowerRight.expandedTo(upperLeft) - upperLeft));
}

MarginRect RenderElement::absoluteAnchorRectWithScrollMargin(bool* insideFixed) const
{
    auto anchorRect = absoluteAnchorRect(insideFixed);

    auto& scrollMarginBox = style().scrollMarginBox();
    if (Style::isZero(scrollMarginBox))
        return { anchorRect, anchorRect };

    // The scroll snap specification says that the scroll-margin should be applied in the
    // coordinate system of the scroll container and applied to the rectangular bounding
    // box of the transformed border box of the target element.
    // See https://www.w3.org/TR/css-scroll-snap-1/#scroll-margin.
    auto marginRect = anchorRect;
    marginRect.expand(Style::extentForRect(scrollMarginBox, anchorRect, style().usedZoomForLength()));
    return { marginRect, anchorRect };
}

void RenderElement::paintOutline(PaintInfo& paintInfo, const LayoutRect& paintRect)
{
    if (paintInfo.context().paintingDisabled())
        return;

    if (!hasOutline())
        return;

    Paint::OutlinePainter { paintInfo }.paintOutline(*this, paintRect);
}

void RenderElement::issueRepaintForOutlineAuto(float outlineSize)
{
    auto focusRingRects = Paint::OutlinePainter::collectFocusRingRects(*this, LayoutPoint(), containerForRepaint().renderer.get());

    LayoutRect repaintRect;
    for (auto rect : focusRingRects) {
        rect.inflate(outlineSize);
        repaintRect.unite(rect);
    }
    repaintRectangle(repaintRect);
}

void RenderElement::updateOutlineAutoAncestor(bool hasOutlineAuto)
{
    if (auto* placeholder = dynamicDowncast<RenderMultiColumnSpannerPlaceholder>(*this)) {
        CheckedPtr spanner = placeholder->spanner();
        spanner->setHasOutlineAutoAncestor(hasOutlineAuto);
        spanner->updateOutlineAutoAncestor(hasOutlineAuto);
    }

    for (CheckedRef child : childrenOfType<RenderObject>(*this)) {
        if (hasOutlineAuto == child->hasOutlineAutoAncestor())
            continue;
        child->setHasOutlineAutoAncestor(hasOutlineAuto);
        bool childHasOutlineAuto = child->style().outlineStyle() == OutlineStyle::Auto;
        if (childHasOutlineAuto)
            continue;
        if (auto* element = dynamicDowncast<RenderElement>(child.get()))
            element->updateOutlineAutoAncestor(hasOutlineAuto);
    }
}

bool RenderElement::hasOutlineAnnotation() const
{
    return element() && element()->isLink() && (document().printing() || (view().frameView().paintBehavior() & PaintBehavior::AnnotateLinks));
}

bool RenderElement::hasSelfPaintingLayer() const
{
    if (!hasLayer())
        return false;
    auto& layerModelObject = downcast<RenderLayerModelObject>(*this);
    return layerModelObject.hasSelfPaintingLayer();
}

void RenderElement::pushOntoGeometryMap(RenderGeometryMap& geometryMap, const RenderLayerModelObject* repaintContainer, RenderElement* container, bool containerSkipped) const
{
    bool isFixedPos = isFixedPositioned();
    LayoutSize adjustmentForSkippedAncestor;
    if (containerSkipped) {
        // There can't be a transform between repaintContainer and container, because transforms create containers, so it should be safe
        // to just subtract the delta between the ancestor and container.
        adjustmentForSkippedAncestor = -repaintContainer->offsetFromAncestorContainer(*container);
    }

    bool offsetDependsOnPoint = false;
    LayoutSize containerOffset = offsetFromContainer(*container, LayoutPoint(), &offsetDependsOnPoint);

    bool preserve3D = participatesInPreserve3D();
    if (shouldUseTransformFromContainer(container) && (geometryMap.mapCoordinatesFlags() & MapCoordinatesMode::UseTransforms)) {
        TransformationMatrix t;
        getTransformFromContainer(containerOffset, t);
        t.translateRight(adjustmentForSkippedAncestor.width(), adjustmentForSkippedAncestor.height());

        geometryMap.push(this, t, preserve3D, offsetDependsOnPoint, isFixedPos, isTransformed());
    } else {
        containerOffset += adjustmentForSkippedAncestor;
        geometryMap.push(this, containerOffset, preserve3D, offsetDependsOnPoint, isFixedPos, isTransformed());
    }
}

const RenderElement* RenderElement::pushMappingToContainer(const RenderLayerModelObject* ancestorToStopAt, RenderGeometryMap& geometryMap) const
{
    ASSERT_UNUSED(ancestorToStopAt, ancestorToStopAt != this);

    auto* container = parent();
    if (!container)
        return nullptr;

    // FIXME: this should call offsetFromContainer to share code, but I'm not sure it's ever called.
    LayoutSize offset;
    if (auto* box = dynamicDowncast<RenderBox>(*container))
        offset = -toLayoutSize(box->scrollPosition());

    geometryMap.push(this, offset, false);

    return container;
}

RenderBoxModelObject* RenderElement::offsetParent() const
{
    // If any of the following holds true return null and stop this algorithm:
    // A is the root element.
    // A is the HTML body element.
    // The computed value of the position property for element A is fixed.
    if (isDocumentElementRenderer() || isBody() || (isFixedPositioned() && is<RenderView>(container())))
        return nullptr;

    // If A is an area HTML element which has a map HTML element somewhere in the ancestor
    // chain return the nearest ancestor map HTML element and stop this algorithm.
    // FIXME: Implement!

    // Return the nearest ancestor element of A for which at least one of the following is
    // true and stop this algorithm if such an ancestor is found:
    //     * The element is a containing block of absolutely-positioned descendants (regardless
    //       of whether there are any absolutely-positioned descendants).
    //     * The element is a containing block of fixed-positioned descendants.
    //     * It is the HTML body element.
    //     * The computed value of the position property of A is static and the ancestor
    //       is one of the following HTML elements: td, th, or table.
    //     * Our own extension: if there is a difference in the effective zoom

    bool skipTables = isPositioned();
    float currZoom = style().usedZoom();
    auto* current = parent();
    while (current && (!current->element() || (!current->isBody() && !(isFixedPositioned() ? current->canContainFixedPositionObjects() : current->canContainAbsolutelyPositionedObjects())))) {
        auto* element = current->element();
        if (!skipTables && isAnyOf<HTMLTableElement, HTMLTableCellElement>(element))
            break;

        float newZoom = current->style().usedZoom();
        if (currZoom != newZoom)
            break;
        currZoom = newZoom;
        current = current->parent();
    }

    return dynamicDowncast<RenderBoxModelObject>(current);
}

bool RenderElement::hasViewTransitionName() const
{
    return !style().viewTransitionName().isNone();
}

bool RenderElement::isBeforeContent(const RenderElement* renderer)
{
    return renderer && renderer->isBeforeContent();
}

bool RenderElement::isAfterContent(const RenderElement* renderer)
{
    return renderer && renderer->isAfterContent();
}

bool RenderElement::isBeforeOrAfterContent(const RenderElement* renderer)
{
    return renderer && renderer->isBeforeOrAfterContent();
}

bool RenderElement::requiresRenderingConsolidationForViewTransition() const
{
    return hasViewTransitionName() || capturedInViewTransition();
}

bool RenderElement::isViewTransitionRoot() const
{
    return style().pseudoElementType() == PseudoElementType::ViewTransition;
}

bool RenderElement::checkForRepaintDuringLayout() const
{
    if (!everHadLayout() || hasSelfPaintingLayer() || document().view()->layoutContext().needsFullRepaint())
        return false;

    // Descendants of SVG hidden/resource containers (<defs>, <clipPath>, <mask>, <pattern>)
    // are never painted directly under LBSE, and anonymous SVG containers delegate repaints
    // to their children's self-painting layers. Tracking repaints during layout for either
    // case is wasted work.
    if (isSVGLayerAwareRenderer() && document().settings().layerBasedSVGEngineEnabled()) {
        if (isRenderSVGContainer() && isAnonymous())
            return false;
        if (ancestorsOfType<RenderSVGHiddenContainer>(*this).first())
            return false;
    }

    return true;
}

ImageOrientation RenderElement::imageOrientation() const
{
    auto* imageElement = dynamicDowncast<HTMLImageElement>(element());
    return (imageElement && !imageElement->allowsOrientationOverride())
        ? ImageOrientation(ImageOrientation::Orientation::FromImage)
        : Style::toPlatform(style().imageOrientation());
}

void RenderElement::adjustFragmentedFlowStateOnContainingBlockChangeIfNeeded(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle)
{
    if (fragmentedFlowState() == FragmentedFlowState::NotInsideFlow)
        return;

    // Make sure we invalidate the containing block cache for flows when the contianing block context changes
    // so that styleDidChange can safely use RenderBlock::locateEnclosingFragmentedFlow()
    // FIXME: Share some code with RenderElement::canContain*.
    auto mayNotBeContainingBlockForDescendantsAnymore = oldStyle.position() != style().position()
        || oldStyle.hasTransformRelatedProperty() != style().hasTransformRelatedProperty()
        || oldStyle.willChange() != newStyle.willChange()
        || oldStyle.backdropFilter().isNone() != newStyle.backdropFilter().isNone()
#if HAVE(CORE_MATERIAL)
        || appleVisualEffectNeedsBackdrop(oldStyle.appleVisualEffect()) != appleVisualEffectNeedsBackdrop(newStyle.appleVisualEffect())
#endif
        || oldStyle.usedContain().contains(Style::ContainValue::Layout) != newStyle.usedContain().contains(Style::ContainValue::Layout)
        || oldStyle.usedContain().contains(Style::ContainValue::Size) != newStyle.usedContain().contains(Style::ContainValue::Size);
    if (!mayNotBeContainingBlockForDescendantsAnymore)
        return;

    // Invalidate the containing block caches.
    if (CheckedPtr block = dynamicDowncast<RenderBlock>(*this))
        block->resetEnclosingFragmentedFlowAndChildInfoIncludingDescendants();
    else {
        // Relatively positioned inline boxes can have absolutely positioned block descendants. We need to reset them as well.
        for (CheckedRef descendant : descendantsOfType<RenderBlock>(*this))
            descendant->resetEnclosingFragmentedFlowAndChildInfoIncludingDescendants();
    }
    
    // Adjust the flow tread state on the subtree.
    setFragmentedFlowState(RenderObject::computedFragmentedFlowState(*this));
    for (CheckedRef descendant : descendantsOfType<RenderObject>(*this))
        descendant->setFragmentedFlowState(RenderObject::computedFragmentedFlowState(descendant));
}

void RenderElement::removeFromRenderFragmentedFlow()
{
    ASSERT(fragmentedFlowState() != FragmentedFlowState::NotInsideFlow);
    // Sometimes we remove the element from the flow, but it's not destroyed at that time.
    // It's only until later when we actually destroy it and remove all the children from it.
    // Currently, that happens for firstLetter elements and list markers.
    // Pass in the flow thread so that we don't have to look it up for all the children.
    removeFromRenderFragmentedFlowIncludingDescendants(true);
}

void RenderElement::removeFromRenderFragmentedFlowIncludingDescendants(bool shouldUpdateState)
{
    // Once we reach another flow thread we don't need to update the flow thread state
    // but we have to continue cleanup the flow thread info.
    if (isRenderFragmentedFlow())
        shouldUpdateState = false;

    for (CheckedRef child : childrenOfType<RenderObject>(*this)) {
        if (auto* element = dynamicDowncast<RenderElement>(child.get())) {
            element->removeFromRenderFragmentedFlowIncludingDescendants(shouldUpdateState);
            continue;
        }
        if (shouldUpdateState)
            child->setFragmentedFlowState(FragmentedFlowState::NotInsideFlow);
    }

    // We have to ask for our containing flow thread as it may be above the removed sub-tree.
    CheckedPtr enclosingFragmentedFlow = this->enclosingFragmentedFlow();
    while (enclosingFragmentedFlow) {
        enclosingFragmentedFlow->removeFlowChildInfo(*this);

        if (enclosingFragmentedFlow->fragmentedFlowState() == FragmentedFlowState::NotInsideFlow)
            break;
        CheckedPtr parent = enclosingFragmentedFlow->parent();
        if (!parent)
            break;
        enclosingFragmentedFlow = parent->enclosingFragmentedFlow();
    }
    if (CheckedPtr block = dynamicDowncast<RenderBlock>(*this))
        block->setCachedEnclosingFragmentedFlowNeedsUpdate();

    if (shouldUpdateState)
        setFragmentedFlowState(FragmentedFlowState::NotInsideFlow);
}

void RenderElement::resetEnclosingFragmentedFlowAndChildInfoIncludingDescendants(RenderFragmentedFlow* fragmentedFlow)
{
    if (fragmentedFlow)
        fragmentedFlow->removeFlowChildInfo(*this);

    for (CheckedRef child : childrenOfType<RenderElement>(*this))
        child->resetEnclosingFragmentedFlowAndChildInfoIncludingDescendants(fragmentedFlow);
}

ReferencedSVGResources& RenderElement::ensureReferencedSVGResources()
{
    auto& rareData = ensureRareData();
    if (!rareData.referencedSVGResources)
        rareData.referencedSVGResources = makeUnique<ReferencedSVGResources>(*this);

    return *rareData.referencedSVGResources;
}

ReferencedSVGResources* RenderElement::referencedSVGResources() const
{
    if (!hasRareData())
        return nullptr;

    return rareData().referencedSVGResources.get();
}

void RenderElement::clearReferencedSVGResources()
{
    if (!hasRareData())
        return;

    ensureRareData().referencedSVGResources = nullptr;
}

// This needs to run when the entire render tree has been constructed, so can't be called from styleDidChange.
void RenderElement::updateReferencedSVGResources()
{
    auto referencedElementIDs = ReferencedSVGResources::referencedSVGResourceIDs(protect(style()), protect(document()));
    if (!referencedElementIDs.isEmpty())
        ensureReferencedSVGResources().updateReferencedResources(protect(treeScopeForSVGReferences()), referencedElementIDs);
    else
        clearReferencedSVGResources();
}

bool RenderElement::addReferencedSVGResourceIfNeeded(SVGElement& targetElement, const AtomString& targetID)
{
    return ensureReferencedSVGResources().addReferencedSVGResourceIfNeeded(targetElement, targetID);
}

void RenderElement::repaintRendererOrClientsOfReferencedSVGResources() const
{
    auto* enclosingResourceContainer = lineageOfType<RenderSVGResourceContainer>(*this).first();
    if (!enclosingResourceContainer) {
        repaintOldAndNewPositionsForSVGRenderer();
        return;
    }

    // This implicitly checks if LBSE is activated. If not, no 'RenderSVGResourceContainer' objects are present in the render tree.
    enclosingResourceContainer->repaintAllClients();
}

void RenderElement::repaintClientsOfReferencedSVGResources() const
{
    if (!document().settings().layerBasedSVGEngineEnabled())
        return;

    if (auto* enclosingResourceContainer = lineageOfType<RenderSVGResourceContainer>(*this).first())
        enclosingResourceContainer->repaintAllClients();
}

void RenderElement::repaintOldAndNewPositionsForSVGRenderer() const
{
    auto useUpdateLayerPositionsLogic = [&]() -> std::optional<CheckedPtr<RenderLayer>> {
        if (!document().settings().layerBasedSVGEngineEnabled())
            return std::nullopt;

        // Don't attempt to update anything during layout - the post-layout phase will invoke RenderLayer::updateLayerPosition(), if necessary.
        if (document().view()->layoutContext().isInLayout())
            return std::nullopt;

        // If no layers are available, always use the renderer based repaint() logic.
        if (!hasLayer())
            return std::nullopt;

        // Use the cheaper update mechanism for all SVG renderers -- in proper subtrees, that do not need layout themselves.
        if (!isSVGLayerAwareRenderer() || needsLayout())
            return std::nullopt;

        return std::make_optional(protect(downcast<RenderLayerModelObject>(*this).layer()));
    };

    // LBSE: Instead of repainting the current boundaries, utilize RenderLayer::updateLayerPositionsAfterStyleChange() to repaint
    // the old and the new repaint boundaries, if they differ -- instead of just the new boundaries.
    if (auto layer = useUpdateLayerPositionsLogic()) {
        (*layer.value()).setSelfAndDescendantsNeedPositionUpdate();
        view().layoutContext().markForUpdateLayerPositionsAfterSVGTransformChange();
        return;
    }

    repaint();
}

static RenderObject::BlockContentHeightType includeNonFixedHeight(const RenderObject& renderer)
{
    CheckedRef style = renderer.style();
    if (auto fixedHeight = style->height().tryFixed()) {
        if (CheckedPtr block = dynamicDowncast<RenderBlock>(renderer)) {
            // For fixed height styles, if the overflow size of the element spills out of the specified
            // height, assume we can apply text auto-sizing.
            if (block->effectiveOverflowY() == Overflow::Visible && fixedHeight->resolveZoom(style->usedZoomForLength()) < block->layoutOverflowRect().maxY())
                return RenderObject::OverflowHeight;
        }
        return RenderObject::FixedHeight;
    }
    return RenderObject::FlexibleHeight;
}

void RenderElement::adjustFontSizesOnBlocks(float size, float visibleWidth)
{
    RefPtr document = view().frameView().frame().document();
    if (!document)
        return;

    Vector<int> depthStack;
    int currentDepth = 0;
    int newFixedDepth = 0;

    // We don't apply autosizing to nodes with fixed height normally.
    // But we apply it to nodes which are located deep enough
    // (nesting depth is greater than some const) inside of a parent block
    // which has fixed height but its content overflows intentionally.
    for (CheckedPtr descendant = traverseNext(this, includeNonFixedHeight, currentDepth, newFixedDepth); descendant; descendant = descendant->traverseNext(this, includeNonFixedHeight, currentDepth, newFixedDepth)) {
        while (!depthStack.isEmpty() && currentDepth <= depthStack.last())
            depthStack.removeLast();
        if (newFixedDepth)
            depthStack.append(newFixedDepth);

        int stackSize = depthStack.size();
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*descendant); blockFlow && !blockFlow->isRenderListItem() && (!stackSize || currentDepth - depthStack[stackSize - 1] > TextAutoSizingFixedHeightDepth))
            blockFlow->adjustFontSizes(size, visibleWidth);
        newFixedDepth = 0;
    }

    // Remove style from auto-sizing table that are no longer valid.
    document->textAutoSizing().updateRenderTree();
}

void RenderElement::resetTextAutosizing()
{
    RefPtr document = view().frameView().frame().document();
    if (!document)
        return;

    LOG(TextAutosizing, "RenderElement::resetTextAutosizing()");

    document->textAutoSizing().reset();

    Vector<int> depthStack;
    int currentDepth = 0;
    int newFixedDepth = 0;

    for (CheckedPtr descendant = traverseNext(this, includeNonFixedHeight, currentDepth, newFixedDepth); descendant; descendant = descendant->traverseNext(this, includeNonFixedHeight, currentDepth, newFixedDepth)) {
        while (!depthStack.isEmpty() && currentDepth <= depthStack.last())
            depthStack.removeLast();
        if (newFixedDepth)
            depthStack.append(newFixedDepth);

        int stackSize = depthStack.size();
        if (auto* blockFlow = dynamicDowncast<RenderBlockFlow>(*descendant); blockFlow && !blockFlow->isRenderListItem() && (!stackSize || currentDepth - depthStack[stackSize - 1] > TextAutoSizingFixedHeightDepth))
            blockFlow->resetFontSize();
        newFixedDepth = 0;
    }
}

std::unique_ptr<Style::ComputedStyle> RenderElement::animatedStyle()
{
    std::unique_ptr<Style::ComputedStyle> result;

    if (auto styleable = Styleable::fromRenderer(*this))
        result = styleable->computeAnimatedStyle();

    if (!result)
        result = Style::ComputedStyle::clonePtr(protect(style()));

    return result;
}

static constexpr size_t pseudoElementRendererIndex(PseudoElementType type)
{
    switch (type) {
    case PseudoElementType::Backdrop:   return 0;
    case PseudoElementType::Checkmark:  return 1;
    case PseudoElementType::PickerIcon: return 2;
    default: WTF_UNREACHABLE();
    }
}

SingleThreadWeakPtr<RenderBlockFlow> RenderElement::pseudoElementRenderer(PseudoElementType type) const
{
    if (!hasRareData())
        return nullptr;
    return rareData().pseudoElementRenderers[pseudoElementRendererIndex(type)];
}

void RenderElement::setPseudoElementRenderer(PseudoElementType type, RenderBlockFlow& renderer)
{
    ensureRareData().pseudoElementRenderers[pseudoElementRendererIndex(type)] = renderer;
}

Overflow RenderElement::effectiveOverflowX() const
{
    auto overflowX = style().overflowX();
    if (paintContainmentApplies() && overflowX == Overflow::Visible)
        return Overflow::Clip;
    return overflowX;
}

Overflow RenderElement::effectiveOverflowY() const
{
    auto overflowY = style().overflowY();
    if (paintContainmentApplies() && overflowY == Overflow::Visible)
        return Overflow::Clip;
    return overflowY;
}

FloatRect RenderElement::referenceBoxRect(CSSBoxType boxType) const
{
    // CSS box model code is implemented in RenderBox::referenceBoxRect().

    // For the legacy SVG engine, RenderElement is the only class that's
    // present in the ancestor chain of all SVG renderers. In LBSE the
    // common class is RenderLayerModelObject. Once the legacy SVG engine
    // is removed this function should be moved to RenderLayerModelObject.
    // As this method is used by both SVG engines, we need to place it
    // here in RenderElement, as temporary solution.
    if (!is<SVGElement>(element()) && !is<RenderSVGViewportContainer>(*this))
        return { };

    auto alignReferenceBox = [&](FloatRect referenceBox) {
        // The CSS borderBoxRect() is defined to start at an origin of (0, 0).
        // A possible shift of a CSS box (e.g. due to non-static position + top/left properties)
        // does not effect the borderBoxRect() location. The location information
        // is propagated upon paint time, e.g. via 'paintOffset' when calling RenderObject::paint(),
        // or by altering the RenderLayer TransformationMatrix to include the 'offsetFromAncestor'
        // right in the transformation matrix, when CSS transformations are present (see RenderLayer
        // paintLayerByApplyingTransform() for details).
        //
        // To mimic the expectation for SVG, 'fill-box' must behave the same: if we'd include
        // the 'referenceBox' location in the returned rect, we'd apply the (x, y) location
        // information for the SVG renderer twice. We would shift the 'transform-origin' by (x, y)
        // and at the same time alter the CTM in RenderLayer::paintLayerByApplyingTransform() by
        // including a translation to the enclosing transformed ancestor ('offsetFromAncestor').
        // Avoid that, and move by -nominalSVGLayoutLocation().
        if (isSVGLayerAwareRenderer() && !isRenderSVGRoot() && document().settings().layerBasedSVGEngineEnabled())
            referenceBox.moveBy(-downcast<RenderLayerModelObject>(*this).nominalSVGLayoutLocation());
        return referenceBox;
    };

    auto determineSVGViewport = [&]() {
        RefPtr viewportElement = downcast<SVGElement>(element());

        // RenderSVGViewportContainer is the only possible anonymous renderer in the SVG tree.
        if (!viewportElement && document().settings().layerBasedSVGEngineEnabled()) {
            ASSERT(isAnonymous());
            viewportElement = &downcast<RenderSVGViewportContainer>(*this).svgSVGElement();
        }

        // FIXME: [LBSE] Upstream: Cache the immutable SVGLengthContext per SVGElement, to avoid the repeated RenderSVGRoot size queries in determineViewport().
        ASSERT(viewportElement);
        auto viewportSize = SVGLengthContext(viewportElement.get()).viewportSize().value_or(FloatSize { });
        return FloatRect { { }, viewportSize };
    };

    switch (boxType) {
    case CSSBoxType::ContentBox:
    case CSSBoxType::PaddingBox:
    case CSSBoxType::FillBox:
        return alignReferenceBox(objectBoundingBox());
    case CSSBoxType::BoxMissing:
    case CSSBoxType::BorderBox:
    case CSSBoxType::HalfBorderBox:
    case CSSBoxType::MarginBox:
    case CSSBoxType::StrokeBox:
        return alignReferenceBox(strokeBoundingBox());
    case CSSBoxType::ViewBox:
        return alignReferenceBox(determineSVGViewport());
    }

    ASSERT_NOT_REACHED();
    return { };
}

void RenderElement::establishesTopLayerWillChange()
{
    if (CheckedPtr renderer = dynamicDowncast<RenderLayerModelObject>(this); renderer && renderer->layer())
        protect(renderer->layer())->establishesTopLayerWillChange();

    CheckedPtr renderBox = dynamicDowncast<RenderBox>(this);
    if (!renderBox || !renderBox->isOutOfFlowPositioned())
        return;

    // Remove from the current containing block's out-of-flow list. The renderer will be
    // re-inserted into the correct containing block's list during the next layout.
    RenderBoxModelObject::removeOutOfFlowBox(*renderBox);
    if (CheckedPtr parent = RenderObject::containingBlockForPositionType(PositionType::Static, *renderBox))
        parent->setChildNeedsLayout();
    renderBox->setNeedsLayout();
}

void RenderElement::establishesTopLayerDidChange()
{
    if (CheckedPtr renderer = dynamicDowncast<RenderLayerModelObject>(this); renderer && renderer->layer())
        protect(renderer->layer())->establishesTopLayerDidChange();
}

void RenderElement::markRendererDirtyAfterTopLayerChange(RenderElement* renderer, RenderBoxModelObject* containingBlockBeforeStyleResolution)
{
    auto* renderBox = dynamicDowncast<RenderBox>(renderer);
    if (!renderBox || !renderBox->parent() || !containingBlockBeforeStyleResolution)
        return;
    CheckedPtr newContainingBlock = renderBox->containingBlock();
    ASSERT(newContainingBlock);
    if (containingBlockBeforeStyleResolution == newContainingBlock.get())
        return;

    // Let's carry out the same set of tasks we would normally do when containing block changes for out-of-flow content in RenderBox::styleWillChange.
    if (!renderBox->isOutOfFlowPositioned())
        return;

    RenderBoxModelObject::removeOutOfFlowBox(*renderBox);
    // This is to make sure we insert the box to the correct containing block list during static position computation.
    protect(renderBox->parent())->setChildNeedsLayout();
    newContainingBlock->setChildNeedsLayout();
    renderBox->setNeedsLayout();
}

bool RenderElement::hasEligibleContainmentForSizeQuery() const
{
    auto& type = style().containerType();
    if (type.hasSize())
        return shouldApplySizeContainment();
    if (type.hasInlineSize())
        return shouldApplyInlineSizeContainment();
    // `scroll-state` (without a size axis) establishes no size containment, same as `normal`.
    if (type.isNormal() || type.hasScrollState())
        return true;
    ASSERT_NOT_REACHED();
    return false;
}

void RenderElement::clearNeedsLayoutForSkippedContent()
{
    for (CheckedRef descendant : descendantsOfTypePostOrder<RenderObject>(*this))
        descendant->clearNeedsLayout(HadSkippedLayout::Yes);
    clearNeedsLayout(HadSkippedLayout::Yes);
}

void RenderElement::layoutIfNeeded()
{
    if (!needsLayout())
        return;
    // FIXME: Replace this with ASSERT after fixing FC layout code not calling into child layout.
    if (layoutContext().isSkippedContentForLayout(*this)) {
        clearNeedsLayoutForSkippedContent();
        return;
    }
    layout();
    if (Style::AnchorPositionEvaluator::isAnchorPositioned(style()))
        Style::AnchorPositionEvaluator::captureScrollSnapshots(downcast<RenderBox>(*this));
}

}
